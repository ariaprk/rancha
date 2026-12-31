#pragma once

#include <QString>

#include <string>
#include <vector>

#include "rancha/data_paths.h"
#include "rancha/emulators.h"
#include "rancha/file_kinds.h"

// The cores folders of the RetroArch versions Rancha downloaded (Rancha/.data/tools/retroarch), searched before every
// other place. The same folder RetroArchDownloadsBridge downloads into.
inline std::vector<std::string> ranchaCoresFolders() {
  const QString root = QString::fromStdString(rancha::utf8Of(rancha::dataPaths().tools() / "retroarch"));
  return rancha::ranchaCoresFolders(root.toStdString(), rancha::listFolderNames);
}
