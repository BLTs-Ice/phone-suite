// Adapted from Monologue's src/portalfilepicker.h (MIT, omacom/monologue):
// opens a sound file rather than saving a video.
#pragma once

#include <QVariantMap>

#include "filepicker.h"

class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr);

    void openSound() override;

private slots:
    void handleResponse(uint response, const QVariantMap &results);

private:
    bool connectToRequestPath(const QString &path);
    void clearPending();

    QString m_pendingPath;
    bool m_pending = false;
};
