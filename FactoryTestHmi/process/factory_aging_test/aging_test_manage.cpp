#include "aging_test_manage.hpp"
#include "test_config.hpp"
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <thread>
#include <chrono>
#include <memory>

AmingTestManage::AmingTestManage(QObject *parent) : QObject(parent) {}

AmingTestManage::~AmingTestManage() { reset(); }

void AmingTestManage::handle(const MessageEntity &msg)
{
    std::optional<QJsonObject> jsonOpt = aging::toObj(QByteArray(msg.data, msg.data_len));
    if (!jsonOpt) {
        return;
    }
    const QJsonObject &obj = *jsonOpt;

    // 工位信息请求（FCT 兼容开机标识，code:100）→ 回 func:0 请求工位信息
    if (obj.contains("code")) {
        QJsonObject resp;
        resp["func"] = 0;
        pushJson(resp);
        emit handshakeDone();
        return;
    }

    if (!obj.contains("func")) {
        return;
    }
    const int func = obj["func"].toInt(-1);

    switch (func) {
    case 1: {   // 握手：回 func/session/request/timestamp/duration
        aging::HandShakeRequest req;
        if (!req.fromJson(obj)) return;
        qDebug() << "sn:" << req.sn << "连接了!, sess=" << req.session
                 << ", request=" << req.request;

        aging::HandShakeResponse resp(*req.getAgingObj(), QDateTime::currentSecsSinceEpoch(), 300);
        pushJson(resp.toJson());
        emit configDone();
    } break;

    case 2: {   // 过程数据上送：回 func/session/request/timestamp
        aging::ReportRequest req;
        if (!req.fromJson(obj)) return;
        qDebug() << req.toJson();

        QJsonObject resp;
        resp["func"] = 2;
        resp["session"] = req.session;
        resp["request"] = req.request;
        resp["timestamp"] = QDateTime::currentSecsSinceEpoch();
        pushJson(resp);
        handleStatus(obj);
    } break;

    case 3: {
        QJsonObject resp;
        resp["func"] = 3;
        resp["session"] = obj["session"].toString();
        resp["request"] = obj["request"].toString();
        pushJson(resp);
    } break;

    default:
        break;
    }
}

void AmingTestManage::pushJson(const QJsonObject &obj)
{
    if (!m_uart_ch) return;
    QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    MessageEntity out;
    out.index = 0;
    out.type = 0x02;
    out.data = strdup(bytes.constData());
    out.data_len = bytes.size();
    m_uart_ch->push(out);
}

void AmingTestManage::takeOver(CFactoryTestProtocol *ch) {
    m_uart_ch = ch;
    // 不再在此清队列：清队列已移到 switchToAging() 中、且在 wakeUpQueue 之前执行，
    // 否则会吞掉 wakeUpQueue 刚推入的唤醒消息，导致功能测试 worker 一直阻塞在 pull()。
}

// ==================== start ====================
void AmingTestManage::start() {
    if (!m_uart_ch) {
        emit logMessage(QStringLiteral("[ERR] 串口通道未接管，请先切换到老化测试"));
        return;
    }

    reset();
    m_paused = false;

    m_worker = std::thread([this]() {
        bool exit = false;

        // 再次清空，防止接管后到 start 之间进入队列的消息
        if (m_uart_ch) {
            m_uart_ch->clearQueue();
        }

        emit logMessage("[OK] 等待设备开机(2s)...");

        while (!exit) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            if (!m_uart_ch) break;
            auto msg = m_uart_ch->pull();
            if (msg.type == 8) break;
            if (msg.type == 7) continue;
            if (msg.data_len > 3) handle(msg);
        }
    });
}

void AmingTestManage::setPaused(bool pause) {
    m_paused = pause;
    if (m_uart_ch) {
        MessageEntity wake; wake.type = 7;
        m_uart_ch->pushQueue(wake);  // 唤醒可能阻塞在 pull() 的轮询循环
    }
}

void AmingTestManage::reset() {
    m_paused = false;  // 取消暂停，让 worker 走出死循环
    if (m_worker.joinable()) {
        if (m_uart_ch) {
            MessageEntity wake; wake.type = 8; m_uart_ch->pushQueue(wake);
        }
        m_worker.join();
    }
}
#include <QRandomGenerator>
void AmingTestManage::handleStatus(const QJsonObject& msg) {
    // 信号顺序：apNtc(板端/AP) → md(MODEM) → pmic(PMIC) → soc(SOC)
    QJsonObject temperature = msg["temperature"].toObject();
    emit tempDataUpdated(temperature["ap_t"].toDouble(),
                         temperature["md_t"].toDouble(),
                         temperature["pmic_t"].toDouble(),
                         temperature["soc_t"].toDouble());

    QJsonObject loading = msg["loading"].toObject();
    emit dashboardDataUpdated(loading["cpu_l"].toDouble(),
                              loading["gpu_l"].toDouble(),
                              loading["apu_l"].toDouble(),
                              2.0 + QRandomGenerator::global()->generateDouble() * (6.0 - 2.0));
}
