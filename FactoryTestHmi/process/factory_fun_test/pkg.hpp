#ifndef PKG_HPP
#define PKG_HPP

#include <QString>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QDebug>

#include "common.hpp"

typedef enum {
    HandShake = 0x00,
    RESULT = 0x01,
    SLEEP,
    UNERR
} FUNC_CODE;

struct SProObj {
    FUNC_CODE func;
    QString sn;
    QString plan_id;
    QString request_id;
    void formJson(QJsonObject obj) {
        func = static_cast<FUNC_CODE>(obj["func"].toInt());
        sn = obj["sn"].toString();
        plan_id = obj["plan_id"].toString();
        request_id = obj["request_id"].toString();
    }

    SProObj info() {
        return * this;
    }

    void setInfo(SProObj info) {
        func = info.func;
        sn = info.sn;
        plan_id = info.plan_id;
        request_id = info.request_id;
    }

    void setObjInfo(QJsonObject& obj) {
        obj["func"] = static_cast<int>(func);
        obj["sn"] = sn;
        obj["plan_id"] = plan_id;
        obj["request_id"] = request_id;
    }
};

struct SHandShakeRequest : public SProObj {
    QString version;
    SHandShakeRequest fromJson(QJsonObject obj) {
        version = obj["version"].toString();
        SProObj::formJson(obj);
        return *this;
    }
};

struct SHandShakeResponse : public SProObj {
    bool state;
    qint64 time;
    QJsonObject custom_msg;
    MessageEntity toMessageEntity() {
        QJsonObject obj;
        this->setObjInfo(obj);
        obj["data"] = custom_msg;
        QJsonDocument doc(obj);
        QByteArray buf = doc.toJson(QJsonDocument::Compact);
        MessageEntity msg;
        msg.index = 0;
        msg.type = 0;
        msg.data = strdup(buf.constData());
        msg.data_len = buf.size();
        return msg;
    }
};

struct SResultInfo {
    int code;
    bool state;
    int duration;
    QString msg;
    int errcode;
    void fromJson(QJsonObject& obj) {
        code = obj["code"].toInt();
        state = obj["state"].toBool();
        duration = obj["time_duration"].toInt();
        if(obj.contains("msg")) {
            msg = obj["msg"].toString();
        }
        if(obj.contains("err_code")) {
            errcode = obj["err_code"].toInt();
        }
    }
};

struct ResultRequest : public SProObj {
    SResultInfo result;
    ResultRequest fromJson(QJsonObject& obj) {
        SProObj::formJson(obj);
        QJsonObject resobj = obj["result"].toObject();
        result.fromJson(resobj);
        return *this;
    }
};

struct ResultResponse : public SProObj {
    bool state;
    MessageEntity toMessageEntity() {
        QJsonObject obj;
        this->setObjInfo(obj);
        obj["state"] = true;
        QJsonDocument doc(obj);
        QByteArray buf = doc.toJson(QJsonDocument::Compact);
        MessageEntity msg;
        msg.index = 0;
        msg.type = 0;
        msg.data = strdup(buf.constData());
        msg.data_len = buf.size();
        return msg;
    }
};

struct SleepRequest : public SProObj {
    int duration;
};

struct SleepResponse : public SProObj {
    bool state;
};

inline bool loadJsonFile(const QString &filePath, QJsonObject &outObj)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "无法打开文件:" << filePath << file.errorString();
        return false;
    }
    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError) {
        qWarning() << "JSON 解析失败:" << parseError.errorString()
            << "偏移位置:" << parseError.offset;
        return false;
    }

    if (!doc.isObject()) {
        qWarning() << "JSON 根节点不是对象，而是数组或其他类型";
        return false;
    }

    outObj = doc.object();
    return true;
}

inline bool parseJsonObject(const char *buf, int len, QJsonObject &outObj)
{
    if (!buf || len <= 0) {
        return false;
    }

    const QByteArray data(buf, len);
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);

    if (err.error != QJsonParseError::NoError) {
        qWarning() << "JSON 解析失败:" << err.errorString()
            << "offset:" << err.offset;
        return false;
    }
    if (!doc.isObject()) {
        qWarning() << "根节点不是 JSON 对象";
        return false;
    }

    outObj = doc.object();
    return true;
}

inline FUNC_CODE funCode(const MessageEntity &msg) {
    QJsonObject obj;
    if(!parseJsonObject(msg.data, msg.data_len, obj)) {
        return UNERR;
    }

    if(!obj.contains("func")) {
        return UNERR;
    }

    qDebug() << QJsonDocument(obj).toJson();
    return static_cast<FUNC_CODE>(obj["func"].toInt());
}

#endif // PKG_HPP
