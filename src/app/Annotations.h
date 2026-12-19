// Per-line annotations: a free-text note attached to one log line. Unlike a
// bookmark (which snapshots the whole view), an annotation is light per-line
// metadata. It reuses the bookmark *anchor* (source path + source line number +
// packed timestamp) so a note re-attaches to the same line after the log grows,
// rotates, or is re-merged. Persisted as one JSON file per note under
//   %LOCALAPPDATA%\LogViewNG\annotations\<id>.json
// (one file each so a single corrupt note never takes down the rest).
#pragma once

#include <string>
#include <vector>

#include "app/Bookmarks.h"  // BmAnchor

namespace lv {

struct Annotation {
    std::string  id;          // "an_YYYYMMDD_HHMMSS_mmm"; file stem + sort key
    BmAnchor     anchor;      // identity of the annotated line
    std::wstring text;        // the note title (Name field)
    std::wstring description; // optional details (Description field)
    std::string  created;     // "YYYY-MM-DD HH:MM:SS" for display
    long long    missingSince = 0;  // epoch secs the source first went missing (0 = present)

    std::string ToJson() const;
    static bool FromJson(const std::string& s, Annotation& out);
};

class AnnotationStore {
public:
    bool Load();                       // enumerate + parse the annotations folder
    std::vector<Annotation>& items() { return items_; }
    const std::vector<Annotation>& items() const { return items_; }

    Annotation& add(Annotation a);     // assigns id+created if empty, persists
    bool saveOne(const Annotation& a) const;  // atomic write of one file
    void remove(const std::string& id);       // also deletes the file
    void clear();                             // deletes every an_*.json
    Annotation* find(const std::string& id);

    // Garbage-collect notes whose source log has been deleted, in two halves so
    // the slow part can run off the UI thread (a source on a network share can
    // take seconds to stat):
    //   ProbeSources — pure, thread-safe: which of `paths` exist right now;
    //   ApplyPresence — UI thread: for each note id → present?, stamp
    //     `missingSince` the first time it's gone (reset if it returns) and
    //     delete notes gone for >= graceDays (graceDays <= 0 = never delete).
    //     Ids no longer in the store (removed meanwhile) are ignored.
    // Returns # deleted. SweepOrphans = both halves inline.
    struct Presence { std::string id; bool present; };
    static std::vector<Presence> ProbeSources(const std::vector<std::pair<std::string, std::wstring>>& idPaths);
    std::vector<std::pair<std::string, std::wstring>> SourcePaths() const;
    int ApplyPresence(const std::vector<Presence>& p, int graceDays);
    int SweepOrphans(int graceDays) { return ApplyPresence(ProbeSources(SourcePaths()), graceDays); }

    static std::wstring FolderPath();  // %LOCALAPPDATA%\LogViewNG\annotations
    static std::wstring FilePath(const std::string& id);

private:
    std::vector<Annotation> items_;
};

}  // namespace lv
