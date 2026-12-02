//
// Created by panshiquan on 2026/5/13.
//
#include "test_manage.hpp"
#include "aging_test_manage.hpp"
#include "pkg.hpp"

#include <QApplication>


// ==================== openSerial ====================
void TestManage::openSerial() {
    qDebug() << "path:" <<  QApplication::applicationDirPath();
    if (m_connect_protocol) {
        m_connect_protocol->reset();
        delete m_connect_protocol;
        m_connect_protocol = nullptr;
    }

    auto cfg = Config::instance();
    m_connect_protocol = new CFactoryTestProtocol(
        new SerialChannel(cfg->connectSerial().com,
                          static_cast<QSerialPort::BaudRate>(cfg->connectSerial().baud_rate)));
    m_connect_protocol->start();

    m_working = true;
    m_worker = std::thread([this]() {
        while (m_working) {
            // 老化模式：休眠让出串口，由老化管理器独占通道
            if (m_mode == TestMode::AGING) {
                std::this_thread::sleep_for(std::chrono::seconds(2));
                continue;
            }

            auto msg = m_connect_protocol->pull();
            // 老化模式下功能 worker 不再处理任何消息，直接回到休眠
            if (m_mode == TestMode::AGING) {
                continue;
            }
            if (msg.data_len > 3) {
                //handleMsg(msg);
                handleProMsg(msg);
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
    });
}

// ==================== switchToAging ====================
void TestManage::switchToAging() {
    reset();                                          // 复位功能测试（m_mode→FUNC，停旧老化）
    AmingTestManage::instance()->reset();             // 确保旧老化 worker 已退出
    m_mode = TestMode::AGING;                         // 设置老化模式（在 reset 之后）
    m_connect_protocol->clearQueue();                 // 先清残留（旧尾巴 + 功能测试残留）
    m_connect_protocol->wakeUpQueue();                // 再唤醒功能 worker，让其看到 AGING 后休眠
    AmingTestManage::instance()->takeOver(m_connect_protocol);
}

// ==================== switchToFunctional ====================
void TestManage::switchToFunctional() {
    AmingTestManage::instance()->reset();             // 停止老化 worker
    m_connect_protocol->clearQueue();                 // 先清队列（此时 worker 还在 AGING 睡眠）
    m_mode = TestMode::FUNC;                          // 再切模式，worker 下次循环安全 pull
    reset();                                          // 功能测试 UI 回 Idle
}

// ==================== switchToLogExtract ====================
void TestManage::switchToLogExtract() {
    AmingTestManage::instance()->reset();
    if (m_connect_protocol)
        m_connect_protocol->clearQueue();
    m_mode = TestMode::FUNC;
    reset();
}

void TestManage::handleProMsg(const MessageEntity &msg) {
    FUNC_CODE func = funCode(msg);
    if(func == UNERR) {
        qDebug() << "未知类型或解码失败!";
        return;
    }

    switch (func) {
    case HandShake: {
        QJsonObject obj;
        if(!parseJsonObject(msg.data, msg.data_len, obj)) {
            qDebug() << "未知类型或解码失败!";
            return;
        }
        SHandShakeRequest res = SHandShakeRequest().fromJson(obj);
        SHandShakeResponse response;
        response.time = QDateTime::currentMSecsSinceEpoch();
        response.state = true;
        response.setInfo(res.info());
        if(!loadJsonFile(QString(PROJECT_DIR) + "/config/cfg.json", response.custom_msg)) {
            qDebug() << "未知类型或解码失败!";
            return;
        }
        m_connect_protocol->push(response.toMessageEntity());
        handleHandShake();
    } break;

    case RESULT: {
        QJsonObject obj;
        if(!parseJsonObject(msg.data, msg.data_len, obj)) {
            qDebug() << "未知类型或解码失败!";
            return;
        }
        ResultRequest res = ResultRequest().fromJson(obj);
        qDebug() << "结果上报 code:" << res.result.code
                 << (res.result.state ? "PASS" : "FAIL")
                 << "msg:" << res.result.msg;
        emit itemResultReceived(res.result.code, res.result.state ? 1 : 0, res.result.msg);

        ResultResponse response;
        response.setInfo(res.info());
        response.state = true;
        response.setInfo(res.info());
        m_connect_protocol->push(response.toMessageEntity());
        handleBusyMsg(res);
    } break;

    default: break;
    }
}

// ==================== reset ====================
void TestManage::reset() {
    if (m_flowController) {
        m_flowController->cancelAll();
    }

    QVector<TestRunItem> plan = Config::instance()->enabledTestPlan();
    m_flowController->loadTestPlan(plan);

    m_state = Idle;
    emit stateChanged(m_state);
}

// ==================== start ====================
void TestManage::start() {
    if (m_state != Idle) return;

    QVector<TestRunItem> plan = Config::instance()->enabledTestPlan();
    m_flowController->loadTestPlan(plan);
    m_flowController->setAllStandby();

    m_state = Standby;
    emit stateChanged(m_state);
}

// ==================== 构造 / 析构 ====================
TestManage::TestManage() {
    m_rt = RtModel::instance();
    m_flowController = new TestFlowController(m_rt, this);

    QObject::connect(this, &TestManage::startAllRequested,
                     m_flowController, &TestFlowController::startAll,
                     Qt::QueuedConnection);
    QObject::connect(this, &TestManage::itemResultReceived,
                     m_flowController, &TestFlowController::onItemResultReceived,
                     Qt::QueuedConnection);

    QObject::connect(m_flowController, &TestFlowController::allItemsFinished,
                     this, [this]() {
        if (m_state == Busy) {
            int fail = m_rt->fail_num().toInt();
            emit testFinished(fail);
            qDebug() << "所有测试项已完成" << (fail == 0 ? "PASS" : "FAIL");
            m_state = Standby;
            emit stateChanged(m_state);
        }
    });

    openSerial();
    reset();
}

TestManage::~TestManage() {
    m_working = false;
    // 先停协议并唤醒阻塞在 pull() 的线程，再 join，避免退出时卡死
    if (m_connect_protocol) {
        m_connect_protocol->reset();
        delete m_connect_protocol;
        m_connect_protocol = nullptr;
    }
    if (m_worker.joinable())
        m_worker.join();
}

// ==================== handleHandShake ====================
void TestManage::handleHandShake() {
    m_state.store(Busy);
    emit stateChanged(m_state);
    emit handshakeDone();
    emit startAllRequested();
}

// ==================== handleBusyMsg ====================
void TestManage::handleBusyMsg(ResultRequest &request) {
    qDebug() << "测项结果上报 code:" << request.result.code << (request.result.state ? "PASS" : "FAIL") << request.result.msg;
    emit itemResultReceived(request.result.code, request.result.state, request.result.msg);
}

