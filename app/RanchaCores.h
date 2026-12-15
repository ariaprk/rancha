#pragma once

#include <QStandardPaths>
#include <QString>

#include <string>
#include <vector>

#include "rancha/emulators.h"

// The cores folders of the RetroArch versions Rancha downloaded (tools/retroarch), searched before every other place.
// The same folder RetroArchDownloadsBridge downloads into.
inline std::vector<std::string> ranchaCoresFolders() {
  const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                       QStringLiteral("/rancha/tools/retroarch");
  return rancha::ranchaCoresFolders(root.toStdString(), rancha::listFolderNames);
}
