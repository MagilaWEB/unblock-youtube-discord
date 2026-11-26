export module unblock.changelog;

import std;

/** One release from the GitHub Releases API, trimmed to what the "What's new"
 *  card shows. */
export struct ChangelogEntry
{
	std::string tag;	 // tag_name
	std::string name;	 // release title
	std::string date;	 // published_at (as reported by GitHub)
	std::string body;	 // first lines of the description

	bool operator==(const ChangelogEntry&) const = default;
};

/** Parses the JSON array returned by the GitHub Releases API into the newest
 *  `limit` releases. Pure function: no I/O, unit-testable. Only the fields the
 *  card needs are extracted, so the parser does not depend on a JSON library. */
export std::vector<ChangelogEntry> parseReleases(std::string_view json, std::size_t limit = 5);

/** Serializes entries plus a "saved at" epoch into the cache file text.
 *  Records are newline-separated, fields are `key=value` lines, and the body's
 *  newlines are escaped as `\n`. */
export std::string serializeChangelog(std::int64_t saved_at_epoch, const std::vector<ChangelogEntry>& entries);

/** Parses the cache file text produced by serializeChangelog(). Returns the
 *  saved-at epoch and the entries, or nullopt when the text is not a
 * cache. */
export std::optional<std::pair<std::int64_t, std::vector<ChangelogEntry>>> parseChangelogCache(std::string_view text);

/** Cache TTL: entries older than this are considered stale and trigger a
 *  refresh attempt (the cached copy is still shown meanwhile). */
export inline constexpr std::int64_t c_changelogCacheTtlSeconds{ 12 * 60 * 60 };
