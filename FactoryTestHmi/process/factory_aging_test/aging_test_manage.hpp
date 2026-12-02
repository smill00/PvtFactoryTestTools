#ifndef AGING_TEST_MANAGE_HPP
#define AGING_TEST_MANAGE_HPP

#include <QObject>
#include <thread>

#include "factory_protocol.hpp"
#include "aging_msg.hpp"

class AmingTestManage : public QObject {
    Q_OBJECT
    DECLARE_SINGLETON(AmingTestManage)

public:
    void takeOver(CFactoryTestProtocol* ch);

    Q_INVOKABLE void start();
    Q_INVOKABLE void reset();
    Q_INVOKABLE void setPaused(bool pause);

signals:
    void logMessage(const QString &msg);
    void handshakeDone();
    void configDone();
    void tempDataUpdated(double apNtc, double md, double pmic, double soc);
    void dashboardDataUpdated(double cpu, double gpu, double apu, double freq);

private:
    AmingTestManage(QObject* parent = nullptr);
    ~AmingTestManage() override;


    void handle(const MessageEntity& msg);
    void pushJson(const QJsonObject &obj);

    bool pushHandshake(bool &exit);
    bool pushConfig(bool &exit);
    /** 下发老化测试项列表（code=102） */
    void pushTestItems();
    void pushStatusQuery();
    void handleStatus(const QJsonObject& msg);

    CFactoryTestProtocol* m_uart_ch = nullptr;
    std::thread m_worker;
    std::atomic<bool> m_paused{false};

    aging::AgingState m_state = aging::AgingState::Procedure;
};

#endif
