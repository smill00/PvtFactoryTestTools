#ifndef AGING_MSG_HPP
#define AGING_MSG_HPP

#include <QString>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonValue>
#include <QJsonParseError>
#include <QByteArray>

#include <optional>

namespace aging {

struct AgingState {
    enum Value {
        Err       = -1,
        Procedure   = 0,
        Handshake = 1,
        Report    = 2,
        Exit      = 3
    };

    Value value = Err;

    AgingState() = default;
    AgingState(Value v) : value(v) {}

    static AgingState fromCode(int code) {
        switch (code) {
        case Handshake: return Handshake;
        case Report:    return Report;
        case Exit:      return Exit;
        default:        return Err;
        }
    }

    int getCode() const { return static_cast<int>(value); }

    bool operator==(const AgingState& o) const { return value == o.value; }
    bool operator!=(const AgingState& o) const { return value != o.value; }
};

// ---------------- 工具函数 ----------------

inline QString getAsString(const QString& key, const QJsonObject& obj) {
    if (!obj.contains(key) || obj.value(key).isNull()) return QString();
    const QJsonValue v = obj.value(key);
    return v.isString() ? v.toString() : QString();
}

inline int getAsInt(const QString& key, const QJsonObject& obj) {
    if (!obj.contains(key) || obj.value(key).isNull()) return -1;
    const QJsonValue v = obj.value(key);
    return v.isDouble() ? v.toInt(-1) : -1;
}

// ★ 新增：读取浮点字段（温度/负载等）
inline float getAsFloat(const QString& key, const QJsonObject& obj) {
    if (!obj.contains(key) || obj.value(key).isNull()) return 0.0f;
    const QJsonValue v = obj.value(key);
    return v.isDouble() ? static_cast<float>(v.toDouble()) : 0.0f;
}

// ★ 新增：安全读取嵌套对象（loading / temperature / current）
inline QJsonObject getAsObject(const QString& key, const QJsonObject& obj) {
    if (!obj.contains(key) || obj.value(key).isNull()) return QJsonObject();
    const QJsonValue v = obj.value(key);
    return v.isObject() ? v.toObject() : QJsonObject();
}

inline std::optional<QJsonObject> toObj(const QByteArray& data) {
    if (data.isEmpty()) return std::nullopt;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    return doc.object();
}

inline AgingState getAgingState(const QJsonObject& obj) {
    if (!obj.contains("func") || obj.value("func").isNull()) return AgingState::Err;
    const QJsonValue v = obj.value("func");
    return v.isDouble() ? AgingState::fromCode(v.toInt(-1)) : AgingState::Err;
}

inline QByteArray toByteArray(const QJsonObject& obj) {
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

// ---------------- 结构体 ----------------

struct AgingObj {
    AgingState state;
    QString session;
    QString request;

    AgingObj() = default;
    AgingObj(AgingState ste, const QString& ses, const QString& rest)
        : state(ste), session(ses), request(rest) {}
    AgingObj(const AgingObj&) = default;
    AgingObj& operator=(const AgingObj&) = default;

    virtual ~AgingObj() = default;

    virtual bool fromJson(const QJsonObject& obj) {
        if (obj.isEmpty()) return false;
        if (!obj.contains("func")    || obj.value("func").isNull())    return false;
        if (!obj.contains("session") || obj.value("session").isNull()) return false;
        if (!obj.contains("request") || obj.value("request").isNull()) return false;

        const QJsonValue funcVal    = obj.value("func");
        const QJsonValue sessionVal = obj.value("session");
        const QJsonValue requestVal = obj.value("request");
        if (!funcVal.isDouble() || !sessionVal.isString() || !requestVal.isString()) {
            return false;
        }

        state   = AgingState::fromCode(funcVal.toInt(-1));
        session = sessionVal.toString();
        request = requestVal.toString();
        return true;
    }

    virtual QJsonObject toJson() const {
        QJsonObject obj;
        obj.insert("func", state.getCode());
        obj.insert("session", session);
        obj.insert("request", request);
        return obj;
    }

    AgingObj*       getAgingObj()       { return this; }
    const AgingObj* getAgingObj() const { return this; }
};

// 设备端 -> 服务器：设备发送握手请求，服务器解码
struct HandShakeRequest : AgingObj {
    QString sn;

    HandShakeRequest() = default;
    HandShakeRequest(const AgingObj& obj, const QString& sn)
        : AgingObj(obj), sn(sn) {}

    // ★ 新增：服务器解码用
    bool fromJson(const QJsonObject& obj) override {
        if (!AgingObj::fromJson(obj)) return false;
        sn = getAsString("sn", obj);
        return !sn.isEmpty();
    }

    QJsonObject toJson() const override {
        QJsonObject obj = AgingObj::toJson();
        obj.insert("sn", sn);
        return obj;
    }

    QByteArray toByteArray() const {
        return QJsonDocument(toJson()).toJson(QJsonDocument::Compact);
    }
};

// 设备端 -> 服务器：老化过程请求/状态上报的基础请求，服务器解码
struct AgingRequest : AgingObj {
    QString sn;
    int timestamp = 0;
    int duration  = 0;

    AgingRequest() = default;
    AgingRequest(const AgingObj& obj, const QString& sn, int timestamp, int duration)
        : AgingObj(obj), sn(sn), timestamp(timestamp), duration(duration) {}

    // ★ 新增：服务器解码用
    bool fromJson(const QJsonObject& obj) override {
        if (!AgingObj::fromJson(obj)) return false;
        sn        = getAsString("sn", obj);
        timestamp = getAsInt("timestamp", obj);
        duration  = getAsInt("duration", obj);
        return !sn.isEmpty() && timestamp > 0 && duration > 0;
    }

    QJsonObject toJson() const override {
        QJsonObject obj = AgingObj::toJson();
        obj.insert("sn", sn);
        obj.insert("timestamp", timestamp);
        obj.insert("duration", duration);
        return obj;
    }
};

struct HandShakeResponse : AgingObj {
    int timestamp = 0;
    int duration  = 0;

    HandShakeResponse(AgingObj obj, int ts, int dt) : AgingObj(obj),timestamp(ts), duration(dt){}

    bool fromJson(const QJsonObject& obj) override {
        if (!AgingObj::fromJson(obj)) return false;
        timestamp = getAsInt("timestamp", obj);
        duration  = getAsInt("duration", obj);
        return timestamp > 0 && duration > 0;
    }

    QJsonObject toJson() const override {
        QJsonObject obj = AgingObj::toJson();
        obj.insert("timestamp", timestamp);
        obj.insert("duration", duration);
        return obj;
    }
};

// 设备端 -> 服务器：老化负载/温度/电流上报，服务器解码
struct ReportRequest : AgingRequest {
    float cpu_l  = 0;
    float gpu_l  = 0;
    float apu_l  = 0;
    float pmic_t = 0;
    float md_t   = 0;
    float ap_t   = 0;
    float soc_t  = 0;
    float soc_c  = 0;

    ReportRequest() = default;
    ReportRequest(const AgingObj& obj, const QString& sn, int timestamp, int duration)
        : AgingRequest(obj, sn, timestamp, duration) {}

    // ★ 新增：服务器解码用
    bool fromJson(const QJsonObject& obj) override {
        if (!AgingRequest::fromJson(obj)) return false;

        const QJsonObject loading = getAsObject("loading", obj);
        cpu_l = getAsFloat("cpu_l", loading);
        gpu_l = getAsFloat("gpu_l", loading);
        apu_l = getAsFloat("apu_l", loading);

        const QJsonObject temperature = getAsObject("temperature", obj);
        pmic_t = getAsFloat("pmic_t", temperature);
        md_t   = getAsFloat("md_t",   temperature);
        ap_t   = getAsFloat("ap_t",   temperature);
        soc_t  = getAsFloat("soc_t",  temperature);

        const QJsonObject current = getAsObject("current", obj);
        soc_c = getAsFloat("soc_c", current);

        return true;
    }

    QJsonObject toJson() const override {
        QJsonObject obj = AgingRequest::toJson();

        QJsonObject loading;
        loading.insert("cpu_l", static_cast<double>(cpu_l));
        loading.insert("gpu_l", static_cast<double>(gpu_l));
        loading.insert("apu_l", static_cast<double>(apu_l));
        obj.insert("loading", loading);

        QJsonObject temperature;
        temperature.insert("pmic_t", static_cast<double>(pmic_t));
        temperature.insert("md_t",   static_cast<double>(md_t));
        temperature.insert("ap_t",   static_cast<double>(ap_t));
        temperature.insert("soc_t",  static_cast<double>(soc_t));
        obj.insert("temperature", temperature);

        QJsonObject current;
        current.insert("soc_c", static_cast<double>(soc_c));
        obj.insert("current", current);

        return obj;
    }

    QByteArray toByteArray() const {
        return QJsonDocument(toJson()).toJson(QJsonDocument::Compact);
    }
};

} // namespace aging
#endif // AGING_MSG_HPP