#pragma once

#include <QObject>
#include <QString>

// Shared by Phone and Messages. Compatibility with older agents is intentional:
// no reported SIM capability leaves the existing provider controls available.
class RadioStatus : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString warning READ warning NOTIFY changed)
    Q_PROPERTY(bool canUnlock READ canUnlock NOTIFY changed)
    Q_PROPERTY(int activeCall READ activeCall NOTIFY changed)
    Q_PROPERTY(QString access READ access NOTIFY changed)
public:
    void subscribe();
    void refresh(bool available);
    QString sim() const { return m_sim; }
    int activeCall() const { return m_id; }
    QString access() const { return m_bearer; }
    Q_INVOKABLE void openSettings() const;
    QString warning() const;
    bool canUnlock() const { return m_sim == "pin" || m_sim == "puk"; }

public slots:
    void receive(const QString &json);

signals:
    void changed();

private:
    QString m_sim, m_bearer;
    int m_id = -1;
    quint64 m_revision = 0;
};
