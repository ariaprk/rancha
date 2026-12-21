#pragma once
// The picture of a song for a desktop notification: its embedded cover, scaled down and saved in Rancha's cache
// folder (so the notification service can read it by path). Returns the file's path, or "" when there is no cover.
#include <QString>

QString notificationCoverPath(const QString& audioPath);
