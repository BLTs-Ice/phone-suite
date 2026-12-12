#pragma once

#include <QJsonObject>
#include <QSet>

namespace Voice {
// Require both a live event subscription and a matching status snapshot.
// Never keep phone numbers, message content or an earlier connection's state.
class CallGate {
public:
    void connected(bool online) {
        subscribed = online;
        active.clear();
    }
    void event(const QJsonObject &o) {
        const int id = o["id"].toInt(-1);
        if (!subscribed || id < 0 || id > 255)
            return;
        if (o["state"] == QStringLiteral("active"))
            active.insert(id);
        else
            active.remove(id);
    }
    bool pending() const { return !active.isEmpty(); }
    int selected(const QJsonObject &status) const {
        const int id = status["call_id"].toInt(-1);
        if (!subscribed || !active.contains(id) || status["call"] != QStringLiteral("active"))
            return -1;
        return id;
    }

private:
    bool subscribed = false;
    QSet<int> active;
};
} // namespace Voice
