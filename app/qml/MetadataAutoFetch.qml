import QtQuick
import Rancha

// Automatic metadata fill for games (store-imported and custom ones), without any dialog.
//
// Only the parts that are still empty are fetched and written; anything the user (or the store) already has
// stays untouched. The explicit multi-selection "Fetch metadata" action is the only mode that overwrites
// existing details/artwork, matching the item editor's manual Fetch metadata dialog.
//
// One item is processed at a time and every request is asynchronous, so a slow or blocked site never freezes
// the app. A run stops after a few consecutive failures instead of hammering a filtered host; the next time the
// user enters the Games page another attempt is made.
Item {
  id: root
  visible: false
  width: 0
  height: 0

  signal finished(int updated, int failed, int total, bool explicitRun)

  property bool running: false
  property var queue: []
  property var attempted: ({})
  property var videoTried: ({})   // folder id -> {name, at}: the last automatic cover attempt (retried after a while)
  property string currentCandidateThumb: ""
  property var currentEntry: null
  property string currentId: ""
  property string currentKind: ""
  property string currentName: ""
  property string currentStore: ""
  property string currentStoreId: ""
  property var currentNeeds: ({})
  property bool needDescription: false
  property bool needTags: false
  property bool needCover: false
  property bool needWallpaper: false
  property var triedLookupKeys: ({})
  property string lookupSource: ""
  property string lookupId: ""

  property bool directSteamTried: false
  property bool fromDirectSteam: false
  property bool searched: false
  property var candidates: []
  property int candidateIndex: 0
  property var details: null
  property var coverQueue: []
  property int coverIndex: 0
  property var wallpaperQueue: []
  property int wallpaperIndex: 0
  property string gotCoverFile: ""
  property string gotCoverUrl: ""
  property string gotWallpaperFile: ""
  property string gotWallpaperUrl: ""
  property string gotDescription: ""
  property var gotTags: []
  property string lastError: ""
  property int ticket: -1
  property string phase: ""

  property int updatedCount: 0
  property int failedCount: 0
  property int doneCount: 0
  property int totalCount: 0
  property int consecutiveFailures: 0
  property bool explicitRun: false

  function videoAttemptFresh(id, name) {
    const record = root.videoTried[id]
    if (!record || record.name !== name) return false
    return Date.now() - Number(record.at || 0) < 90000
  }

  function hasSources(kind) {
    return MetadataBridge.sources(String(kind || "")).length > 0
  }

  function activeSourceIds() {
    const out = []
    for (const source of MetadataBridge.sources(root.currentKind)) {
      if (!source.needsKey || source.hasKey) out.push(source.id)
    }
    return out
  }

  function missingParts(item) {
    const hasDescription = String(item.description || "").trim() !== ""
    const hasTags = item.tags && item.tags.length > 0
    const hasCover = String(item.coverUrl || "").trim() !== ""
    const hasWallpaper = LibraryModel.hasWallpaper(String(item.kind || ""), String(item.parentId || ""))
    const hasFullScreen = !hasWallpaper || String(item.wallpaperUrl || "").trim() !== ""
    return {
      wantText: !hasDescription || !hasTags,
      wantCover: !hasCover,
      wantWallpaper: hasWallpaper && !hasFullScreen
    }
  }

  function explicitNeeds(item) {
    const hasWallpaper = LibraryModel.hasWallpaper(String(item.kind || ""), String(item.parentId || ""))
    return { wantText: true, wantCover: true, wantWallpaper: hasWallpaper }
  }

  function hasMissing(needs) {
    return needs.wantText || needs.wantCover || needs.wantWallpaper
  }

  function hasRemaining() {
    return (root.needDescription && root.gotDescription === "")
        || (root.needTags && root.gotTags.length === 0)
        || (root.needCover && root.gotCoverFile === "")
        || (root.needWallpaper && root.gotWallpaperFile === "")
  }

  function hasAnyGot() {
    return root.gotDescription !== "" || root.gotTags.length > 0
        || root.gotCoverFile !== "" || root.gotWallpaperFile !== ""
  }

  function isScheduled(id, mode) {
    if (root.currentEntry && root.currentEntry.id === id && root.currentEntry.mode === mode) return true
    for (const entry of root.queue) {
      if (entry.id === id && entry.mode === mode) return true
    }
    if (root.running && root.attempted[id + ":" + mode]) return true
    return false
  }

  function enqueue(entries, report) {
    let added = 0
    for (const entry of entries) {
      if (!entry || !entry.id) continue
      const item = LibraryModel.itemById(entry.id)
      if (!item.id || !root.hasSources(item.kind)) continue
      if (entry.mode === "missing") {
        const needs = root.missingParts(item)
        if (!root.hasMissing(needs)) continue
      }
      if (entry.mode === "videoCover") {
        if (String(item.coverUrl || "").trim() !== "") continue
        if (root.videoAttemptFresh(item.id, String(item.name || "").trim())) continue
      }
      if (root.isScheduled(entry.id, entry.mode)) continue
      const entryReport = entry.report === true || report === true
      root.queue.push({ id: entry.id, mode: entry.mode, report: entryReport })
      if (root.running) {
        root.totalCount += 1
        if (entryReport) root.explicitRun = true
      }
      ++added
    }
    if (added > 0 && !root.running) root.startRun()
    return added
  }

  // One attempt for every game in the library whose metadata or artwork is not complete yet.
  function checkGames() {
    const items = []
    const seen = {}
    for (const item of LibraryModel.gameMetadataItems()) {
      if (!item || !item.id || seen[item.id]) continue
      seen[item.id] = true
      const needs = root.missingParts(item)
      if (root.hasMissing(needs)) items.push({ id: item.id, mode: "missing", report: false })
    }
    return root.enqueue(items, false)
  }

  // Video / anime folders that still have no cover: ask the video databases for a poster for each folder.
  function checkVideoFolders() {
    const items = []
    const seen = {}
    for (const item of LibraryModel.videoFolderItems()) {
      if (!item || !item.id || seen[item.id]) continue
      seen[item.id] = true
      if (String(item.coverUrl || "").trim() !== "") continue
      if (root.videoAttemptFresh(item.id, String(item.name || "").trim())) continue
      items.push({ id: item.id, mode: "videoCover", report: false })
    }
    return root.enqueue(items, false)
  }

  // Immediate check after a custom game is saved (only fills what is empty; a manual Fetch metadata result is kept).
  function checkGame(id) {
    if (!id) return 0
    return root.enqueue([{ id: id, mode: "missing", report: false }], false)
  }

  // Explicit user action for a multi-selection: the best match replaces details/artwork.
  function fetchForItems(ids) {
    const items = []
    const seen = {}
    for (const id of (ids || [])) {
      if (!id || seen[id]) continue
      seen[id] = true
      items.push({ id: id, mode: "explicit", report: true })
    }
    return root.enqueue(items, true)
  }

  function startRun() {
    if (root.running) return
    root.attempted = ({})
    root.updatedCount = 0
    root.failedCount = 0
    root.doneCount = 0
    root.totalCount = root.queue.length
    root.consecutiveFailures = 0
    root.explicitRun = false
    for (const entry of root.queue) if (entry.report) root.explicitRun = true
    root.running = true
    root.nextItem()
  }

  function resetItemState() {
    root.ticket = -1
    root.phase = ""
    root.candidates = []
    root.candidateIndex = 0
    root.details = null
    root.coverQueue = []
    root.coverIndex = 0
    root.wallpaperQueue = []
    root.wallpaperIndex = 0
    root.gotCoverFile = ""
    root.gotCoverUrl = ""
    root.gotWallpaperFile = ""
    root.gotWallpaperUrl = ""
    root.gotDescription = ""
    root.gotTags = []
    root.currentCandidateThumb = ""
    root.lastError = ""
    root.directSteamTried = false
    root.fromDirectSteam = false
    root.searched = false
    root.triedLookupKeys = ({})
    root.needDescription = false
    root.needTags = false
    root.needCover = false
    root.needWallpaper = false
    root.lookupSource = ""
    root.lookupId = ""
    root.disarmWatchdog()
  }

  function nextItem() {
    if (!root.running) return
    if (root.queue.length === 0) {
      root.finishRun()
      return
    }
    root.currentEntry = root.queue.shift()
    root.currentId = root.currentEntry.id
    root.attempted[root.currentId + ":" + root.currentEntry.mode] = true
    const item = LibraryModel.itemById(root.currentId)
    if (!item.id || !root.hasSources(item.kind)) {
      root.finishItem(false, "No metadata database is available for this item.", true)
      return
    }
    let needs
    if (root.currentEntry.mode === "explicit") needs = root.explicitNeeds(item)
    else if (root.currentEntry.mode === "videoCover")
      needs = { wantText: false, wantCover: String(item.coverUrl || "").trim() === "", wantWallpaper: false }
    else needs = root.missingParts(item)
    if (root.currentEntry.mode !== "explicit" && !root.hasMissing(needs)) {
      root.finishItem(false, "", true)
      return
    }
    root.currentKind = String(item.kind || "")
    root.currentName = String(item.name || "").trim()
    root.currentStore = String(item.store || "")
    root.currentStoreId = String(item.storeId || "")
    root.resetItemState()
    root.currentNeeds = needs
    root.needDescription = root.currentEntry.mode === "explicit" ? true
                          : root.currentEntry.mode === "videoCover" ? false : !String(item.description || "").trim()
    root.needTags = root.currentEntry.mode === "explicit" ? true
                 : root.currentEntry.mode === "videoCover" ? false : !(item.tags && item.tags.length > 0)
    root.needCover = needs.wantCover
    root.needWallpaper = needs.wantWallpaper
    if (root.currentName === "") {
      root.finishItem(false, "This game has no name to search for.")
      return
    }
    root.startLookup()
  }

  function startLookup() {
    if (!root.running || root.currentId === "") return
    if (!root.directSteamTried && root.currentStore === "Steam" && /^\d+$/.test(root.currentStoreId)) {
      root.directSteamTried = true
      root.fromDirectSteam = true
      root.lookupSource = "steam"
      root.lookupId = root.currentStoreId
      root.startDetails("steam", root.currentStoreId)
      return
    }
    root.startSearch()
  }

  function startSearch() {
    if (!root.running) return
    const sourceIds = root.activeSourceIds()
    if (sourceIds.length === 0) {
      root.finishItem(false, "No metadata database is available for this game.")
      return
    }
    root.searched = true
    root.fromDirectSteam = false
    root.phase = "search"
    root.ticket = MetadataBridge.search(root.currentName, sourceIds, root.currentKind)
    root.armWatchdog()
  }

  function startDetails(source, id) {
    if (!root.running) return
    root.lookupSource = String(source || "")
    root.lookupId = String(id || "")
    root.triedLookupKeys[root.lookupSource + "|" + root.lookupId] = true
    root.details = null
    root.phase = "details"
    root.ticket = MetadataBridge.details(root.lookupSource, root.lookupId)
    root.armWatchdog()
  }

  function normalizeName(value) {
    let text = String(value || "").toLowerCase()
    text = text.replace(/[™®©]/g, "").replace(/['’`]/g, "").replace(/&/g, " and ")
    text = text.replace(/[^a-z0-9\u00c0-\u024f\u0600-\u06ff]+/g, " ").trim()
    return text
  }

  function rankCandidates(found, term) {
    const wanted = root.normalizeName(term)
    const wantsText = root.needDescription || root.needTags
    const wantsArt = root.needCover || root.needWallpaper
    const wantedTokens = wanted.split(" ").filter(Boolean)
    const scored = []
    const wantsVideo = root.currentKind === "video" || root.currentKind === "collection"
    const wantsReading = root.currentKind === "readable"
    for (let i = 0; i < found.length; ++i) {
      const candidate = found[i]
      const name = root.normalizeName(candidate.name)
      let score = 0
      if (wanted !== "" && name !== "" && name === wanted) score += 1000
      else if (wanted !== "" && name !== "" && (name.indexOf(wanted) === 0 || wanted.indexOf(name) === 0)) score += 450
      else if (wanted !== "" && name !== "" && (name.indexOf(wanted) >= 0 || wanted.indexOf(name) >= 0)) score += 320
      else if (wantedTokens.length > 0) {
        const nameTokens = name.split(" ").filter(Boolean)
        let shared = 0
        for (const token of wantedTokens) if (nameTokens.indexOf(token) >= 0) ++shared
        score += Math.round(180 * shared / wantedTokens.length)
      }
      // A video folder must take an anime / series / movie, never the manga with the same name (AniList used
      // to send both, which put a manga cover on e.g. Toradora and Golden Time). Books prefer manga.
      if (wantsVideo && candidate.note === "Manga") score -= 800
      if (wantsReading && candidate.note === "Manga") score += 80
      if (wantsText && candidate.source === "steam") score += 60
      if (wantsText && candidate.source === "steamgriddb") score -= 5
      if (wantsArt && candidate.source === "steamgriddb") score += 30
      if (wantsArt && candidate.source === "steam") score += 10
      scored.push({ candidate: candidate, score: score, index: i })
    }
    scored.sort((a, b) => b.score - a.score || a.index - b.index)
    // A folder cover is fetched without the user looking: only take a close name match (exact, a prefix or
    // one title inside the other), never a loose word overlap that could pick the wrong show.
    const autoMode = root.currentEntry && root.currentEntry.mode === "videoCover"
    const good = autoMode ? scored.filter(entry => entry.score >= 300) : scored
    if (!autoMode) return good.map(entry => entry.candidate)
    // The title match comes first; source only breaks ties between equally relevant names, never beats an
    // exact match with a prefix/partial one. A video folder is not always an anime: it may be a movie or a
    // TV series, so on a tie the general video databases (TVmaze / TMDB) beat the anime ones (Kitsu / AniList);
    // the anime sources remain the fallback when those have no match or their picture host is unreachable.
    const preferred = good.map(entry => {
      const source = entry.candidate.source
      const chosen = source === "tvmaze" || source === "tmdb" ? 30
                   : source === "kitsu" ? 20
                   : source === "anilist" ? 10 : 0
      return { candidate: entry.candidate, score: entry.score * 1000 + chosen, index: entry.index }
    })
    preferred.sort((a, b) => b.score - a.score || a.index - b.index)
    return preferred.map(entry => entry.candidate)
  }

  function tryNextCandidate() {
    if (!root.running) return false
    const limit = Math.min(root.candidates.length, 6)
    while (root.candidateIndex < limit) {
      const candidate = root.candidates[root.candidateIndex]
      root.candidateIndex += 1
      if (!candidate || !candidate.source || !candidate.id) continue
      const key = String(candidate.source) + "|" + String(candidate.id)
      if (root.triedLookupKeys[key]) continue
      root.fromDirectSteam = false
      root.currentCandidateThumb = String(candidate.thumb || "")
      root.startDetails(candidate.source, candidate.id)
      return true
    }
    return false
  }

  function finishCandidate() {
    if (!root.running) return
    if (root.hasRemaining()) {
      // The direct Steam answer may lack an artwork that exists (a few old games have no 600x900 library
      // cover); fall back to searching the other databases for the missing parts.
      if (root.fromDirectSteam && !root.searched) {
        root.fromDirectSteam = false
        root.startSearch()
        return
      }
      if (root.searched && root.tryNextCandidate()) return
      if (root.hasAnyGot()) {
        root.applyAndFinish()
        return
      }
      root.finishItem(false, root.lastError !== "" ? root.lastError : "No metadata was found for this game.")
      return
    }
    root.applyAndFinish()
  }

  function finishLookupFailure(message) {
    root.lastError = message !== "" ? message : root.lastError
    if (root.hasAnyGot()) {
      root.applyAndFinish()
      return
    }
    root.finishItem(false, root.lastError !== "" ? root.lastError : "No metadata was found for this game.")
  }

  function handleSearchDone(ticket, found, message) {
    if (!root.running || ticket !== root.ticket) return
    root.ticket = -1
    root.disarmWatchdog()
    if (message !== "" || !found || found.length === 0) {
      root.finishLookupFailure(message !== "" ? message : "No matches were found for this game.")
      return
    }
    root.candidates = root.rankCandidates(found, root.currentName)
    root.candidateIndex = 0
    if (!root.tryNextCandidate())
      root.finishLookupFailure("No metadata was found for this game.")
  }

  function handleDetailsFailure(message) {
    root.lastError = message !== "" ? message : "No metadata was found for this game."
    if (root.fromDirectSteam && !root.searched) {
      root.fromDirectSteam = false
      root.startSearch()
      return
    }
    if (root.searched && root.tryNextCandidate()) return
    root.finishLookupFailure(root.lastError)
  }

  function handleDetailsDone(ticket, map, message) {
    if (!root.running || ticket !== root.ticket) return
    root.ticket = -1
    root.disarmWatchdog()
    if (message !== "" || !map) {
      root.handleDetailsFailure(message)
      return
    }
    const hasAnything = String(map.title || "") !== "" || String(map.description || "") !== ""
                       || (map.tags && map.tags.length > 0)
                       || (map.covers && map.covers.length > 0)
                       || (map.wallpapers && map.wallpapers.length > 0)
    if (!hasAnything) {
      root.handleDetailsFailure("No metadata was found for this game.")
      return
    }
    root.details = map
    root.receiveDetails(map)
  }

  function pickCovers(list) {
    const valid = (list || []).filter(art => art && art.url)
    const portrait = valid.filter(art => !art.width || !art.height || art.height >= art.width)
    const rest = valid.filter(art => art.width > 0 && art.height > 0 && art.height < art.width)
    return portrait.concat(rest)
  }

  // Full pictures first, then their smaller preview, then the thumbnail the search already returned:
  // when a picture host stalls or rejects one URL the next one can still give the folder its cover.
  function buildCoverQueue(list) {
    const seen = {}
    const out = []
    const add = url => {
      const clean = String(url || "").trim()
      if (clean === "" || seen[clean]) return
      seen[clean] = true
      out.push({ url: clean })
    }
    for (const art of root.pickCovers(list)) {
      add(art.url)
      if (art.thumb) add(art.thumb)
    }
    add(root.currentCandidateThumb)
    return out
  }

  function pickWallpapers(list) {
    const valid = (list || []).filter(art => art && art.url)
    const wide = valid.filter(art => !art.width || !art.height || art.width >= art.height)
    const rest = valid.filter(art => art.width > 0 && art.height > 0 && art.width < art.height)
    const heroes = wide.filter(art => String(art.style || "") === "hero")
    const others = wide.filter(art => String(art.style || "") !== "hero")
    return heroes.concat(others, rest)
  }

  function receiveDetails(map) {
    if (root.needDescription) {
      const description = String(map.description || "").trim()
      if (description !== "" && root.gotDescription === "") root.gotDescription = description
    }
    if (root.needTags && root.gotTags.length === 0 && map.tags && map.tags.length > 0)
      root.gotTags = map.tags.slice(0)
    root.coverQueue = root.needCover ? root.buildCoverQueue(map.covers || []) : []
    root.wallpaperQueue = root.needWallpaper ? root.pickWallpapers(map.wallpapers || []) : []
    root.coverIndex = 0
    root.wallpaperIndex = 0
    root.startCoverDownloads()
  }

  function startCoverDownloads() {
    if (!root.running) return
    if (!root.needCover || root.gotCoverFile !== "") {
      root.startWallpaperDownloads()
      return
    }
    const limit = Math.min(root.coverQueue.length, 3)
    while (root.coverIndex < limit) {
      const art = root.coverQueue[root.coverIndex]
      root.coverIndex += 1
      if (!art || !art.url) continue
      root.phase = "cover"
      root.ticket = MetadataBridge.download(root.lookupSource, String(art.url))
      root.armWatchdog()
      return
    }
    root.startWallpaperDownloads()
  }

  function startWallpaperDownloads() {
    if (!root.running) return
    if (!root.needWallpaper || root.gotWallpaperFile !== "") {
      root.finishCandidate()
      return
    }
    const limit = Math.min(root.wallpaperQueue.length, 3)
    while (root.wallpaperIndex < limit) {
      const art = root.wallpaperQueue[root.wallpaperIndex]
      root.wallpaperIndex += 1
      if (!art || !art.url) continue
      root.phase = "wallpaper"
      root.ticket = MetadataBridge.download(root.lookupSource, String(art.url))
      root.armWatchdog()
      return
    }
    root.finishCandidate()
  }

  function storeCroppedPicture(url, shape) {
    const picture = LibraryModel.openPicture(url)
    if (!picture || !picture.ok) return null
    const view = LibraryModel.cropStep(shape, picture.width, picture.height, {}, "fill", 0, 0)
    const saved = LibraryModel.saveCrop(picture.url, shape, view)
    if (!saved || !saved.ok) return null
    return saved
  }

  function handleDownloadDone(ticket, url, message) {
    if (!root.running || ticket !== root.ticket) return
    root.ticket = -1
    root.disarmWatchdog()
    if (root.phase === "cover") {
      if (message === "" && url) {
        const saved = root.storeCroppedPicture(url, "cover")
        if (saved) {
          root.gotCoverFile = saved.file
          root.gotCoverUrl = saved.url
          root.needCover = false
          root.startWallpaperDownloads()
          return
        }
      }
      if (root.coverIndex < Math.min(root.coverQueue.length, 3)) root.startCoverDownloads()
      else root.startWallpaperDownloads()
      return
    }
    if (root.phase === "wallpaper") {
      if (message === "" && url) {
        const saved = root.storeCroppedPicture(url, "wallpaper")
        if (saved) {
          root.gotWallpaperFile = saved.file
          root.gotWallpaperUrl = saved.url
          root.needWallpaper = false
          root.finishCandidate()
          return
        }
      }
      if (root.wallpaperIndex < Math.min(root.wallpaperQueue.length, 3)) root.startWallpaperDownloads()
      else root.finishCandidate()
    }
  }

  function applyAndFinish() {
    if (!root.running) return
    const item = LibraryModel.itemById(root.currentId)
    if (!item || !item.id) {
      root.finishItem(false, "This game is no longer in the library.")
      return
    }
    const explicit = root.currentEntry && root.currentEntry.mode === "explicit"
    const data = {
      id: item.id,
      kind: item.kind,
      parentId: item.parentId || "",
      name: item.name || "",
      description: item.description || "",
      target: item.target || "",
      tags: item.tags || [],
      hue: item.hue === undefined ? 0 : item.hue,
      coverFile: item.coverFile || "",
      wallpaperFile: item.wallpaperFile || "",
      emulator: item.emulator || "",
      core: item.core || ""
    }
    let changed = false
    if (root.currentNeeds.wantText) {
      if (root.gotDescription !== "" && (explicit || String(data.description).trim() === "")) {
        data.description = root.gotDescription
        changed = true
      }
      if (root.gotTags.length > 0 && (explicit || data.tags.length === 0)) {
        data.tags = root.gotTags.slice(0)
        changed = true
      }
    }
    if (root.gotCoverFile !== "" && String(data.coverFile || "") !== String(root.gotCoverFile)) {
      data.coverFile = root.gotCoverFile
      changed = true
    }
    if (root.gotWallpaperFile !== "" && String(data.wallpaperFile || "") !== String(root.gotWallpaperFile)) {
      data.wallpaperFile = root.gotWallpaperFile
      changed = true
    }
    if (!changed) {
      root.finishItem(false, root.lastError !== "" ? root.lastError : "No new metadata was found for this game.")
      return
    }
    data.quiet = true
    const problem = LibraryModel.saveItem(data)
    if (problem !== "") {
      root.finishItem(false, problem)
      return
    }
    root.finishItem(true, "")
  }

  function finishItem(updated, error, skipped) {
    const failedEntry = root.currentEntry
    const failedName = root.currentName
    root.ticket = -1
    root.phase = ""
    root.disarmWatchdog()
    root.doneCount += 1
    if (skipped === true) {
      // A game that became complete (or has no metadata source) is simply left alone.
    } else if (updated) {
      root.updatedCount += 1
      root.consecutiveFailures = 0
    } else {
      root.failedCount += 1
      root.consecutiveFailures += 1
      root.lastError = error || ""
      if (failedEntry && failedEntry.mode === "videoCover" && failedEntry.id)
        root.videoTried[failedEntry.id] = { name: String(failedName || "").trim(), at: Date.now() }
    }
    root.currentEntry = null
    root.currentId = ""
    root.currentNeeds = ({})
    // A blocked or filtered site should not keep an automatic check busy for every game; the next visit tries again.
    // A user-requested multi-selection is finished for every chosen game instead.
    if (!root.explicitRun && root.consecutiveFailures >= 4 && root.queue.length > 0) root.queue = []
    Qt.callLater(() => root.nextItem())
  }

  function finishRun() {
    root.running = false
    root.phase = ""
    root.ticket = -1
    root.disarmWatchdog()
    const updated = root.updatedCount
    const failed = root.failedCount
    const total = root.totalCount
    const explicit = root.explicitRun
    root.currentEntry = null
    root.currentId = ""
    root.currentNeeds = ({})
    root.updatedCount = 0
    root.failedCount = 0
    root.doneCount = 0
    root.totalCount = 0
    root.consecutiveFailures = 0
    root.explicitRun = false
    root.finished(updated, failed, total, explicit)
  }

  Timer {
    id: watchdog
    interval: 60000
    repeat: false
    onTriggered: root.handleWatchdog()
  }
  function armWatchdog() { watchdog.restart() }
  function disarmWatchdog() { watchdog.stop() }

  function handleWatchdog() {
    if (!root.running || root.ticket === -1) return
    root.ticket = -1
    root.lastError = "The metadata request took too long."
    if (root.phase === "search") {
      root.finishLookupFailure(root.lastError)
      return
    }
    if (root.phase === "details") {
      root.handleDetailsFailure(root.lastError)
      return
    }
    if (root.phase === "cover") {
      if (root.coverIndex < Math.min(root.coverQueue.length, 3)) root.startCoverDownloads()
      else root.startWallpaperDownloads()
      return
    }
    if (root.phase === "wallpaper") {
      if (root.wallpaperIndex < Math.min(root.wallpaperQueue.length, 3)) root.startWallpaperDownloads()
      else root.finishCandidate()
    }
  }

  Connections {
    target: MetadataBridge
    function onSearchDone(ticket, found, message) { root.handleSearchDone(ticket, found, message) }
    function onDetailsDone(ticket, map, message) { root.handleDetailsDone(ticket, map, message) }
    function onDownloadDone(ticket, url, message) { root.handleDownloadDone(ticket, url, message) }
  }
}
