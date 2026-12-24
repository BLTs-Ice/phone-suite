#pragma once

#include <QObject>
#include <QUrl>

// Chooses a vCard file to import. An interface so tests can stand in for the portal.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    virtual void openVCard() = 0;

signals:
    void closed();
    void selected(const QUrl &url);
    void failed(const QString &message);
    // This desktop has no file chooser for apps.
    void unavailable();
};
