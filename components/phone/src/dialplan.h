#pragma once

#include <QJsonObject>
#include <QString>

// One plan per connected modem. Only the agent resolves outgoing calls.
class DialPlan {
public:
    void setCapabilities(const QJsonObject &caps);
    void simEvent(const QJsonObject &event);
    QString destination(const QString &input) const;

private:
    bool m_assist = false;
    QString m_home;
};
