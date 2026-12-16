#pragma once

#include "contactbook.h"

#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QSet>
#include <QTimer>
#include <QVariantList>

// Only the local address book is writable. The Rust client assembles and
// checks every page before returning the SIM's public phonebook.
class SimImport : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(int used READ used NOTIFY changed)
    Q_PROPERTY(int skipped READ skipped NOTIFY changed)
    Q_PROPERTY(int selected READ selected NOTIFY selectionChanged)

public:
    explicit SimImport(ContactBook *book, const QString &run = "/run/cellular",
                       const QString &client = "/usr/bin/cellular", QObject *parent = nullptr);
    ~SimImport() override;
    QString phase() const { return m_phase; }
    QString message() const { return m_message; }
    QVariantList rows() const { return m_rows; }
    int total() const { return m_total; }
    int used() const { return m_used; }
    int skipped() const { return m_used - int(m_cards.size()); }
    int selected() const { return m_selected.size(); }
    Q_INVOKABLE bool supported() const;
    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool checked(int row) const { return m_selected.contains(row); }
    Q_INVOKABLE void select(int row, bool value);
    Q_INVOKABLE void selectAll(bool value);
    Q_INVOKABLE void save();

signals:
    void changed();
    void selectionChanged();
    void imported(int count, const QString &error);

private:
    QJsonObject status() const;
    void reset(const QString &message = {});
    void readEvents();
    void readBook();
    bool preview(const QByteArray &result);
    ContactBook *m_book;
    QString m_run, m_client;
    QLocalSocket *m_events = nullptr;
    QProcess *m_scan = nullptr;
    QTimer m_timeout;
    bool m_subscribed = false;
    QString m_phase = "idle", m_message;
    int m_total = 0, m_used = 0;
    QVariantList m_rows;
    QList<Contact> m_cards;
    QSet<int> m_selected;
};
