#pragma once

#include <QDir>
#include <QStandardPaths>
#include <QString>

#include <string>
#include <vector>

#include "rancha/emulators.h"

/// The folder Rancha downloads RetroArch into (tools/retroarch in the app data folder).
inline QString ranchaRetroArchFolder() {
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/rancha/tools/retroarch");
}

/// The "cores" folders of the RetroArch versions Rancha downloaded, newest first. Searched before any other place.
inline std::vector<std::string> ranchaRetroArchCores() {
  return rancha::ranchaCoresFolders(QDir::toNativeSeparators(ranchaRetroArchFolder()).toStdString(),
                                    rancha::listFolderNames);
}
