#pragma once

#include <QObject>
#include <QString>

// Shared by Phone and Messages. Compatibility with older agents is intentional:
// no reported SIM capability leaves the existing provider controls available.
class RadioStatus : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString warning READ warning NOTIFY changed)
    // Nothing can be sent now, for the reason that warning gives.
    Q_PROPERTY(bool blocked READ blocked NOTIFY changed)
    Q_PROPERTY(bool canUnlock READ canUnlock NOTIFY changed)
    Q_PROPERTY(int activeCall READ activeCall NOTIFY changed)
    Q_PROPERTY(QString access READ access NOTIFY changed)
public:
    enum Feature { Calls, Sms };
    explicit RadioStatus(Feature feature = Calls) : m_feature(feature) {}
    static QString unsupported(Feature feature);
    static QString simPrompt(const QString &state, bool tablet);
    void setTablet(bool tablet) { m_tablet = tablet; }
    void subscribe();
    void refresh(bool available);
    QString sim() const { return m_sim; }
    int activeCall() const { return m_id; }
    QString access() const { return m_bearer; }
    Q_INVOKABLE void openSettings() const;
    QString warning() const;
    bool blocked() const;
    bool canUnlock() const { return !m_tablet && modemText(m_modem).isEmpty() && (m_sim == "pin" || m_sim == "puk"); }
    // What is wrong with a modem in this state, or nothing.
    static QString modemText(const QString &state);

public slots:
    void receive(const QString &json);

signals:
    void changed();

private:
    Feature m_feature;
    bool m_supported = true;
    bool m_tablet = false;
    QString m_sim, m_modem, m_bearer;
    int m_id = -1;
    quint64 m_revision = 0;
};
