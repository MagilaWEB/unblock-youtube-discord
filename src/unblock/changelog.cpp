module;

#include "../core/macros.hpp"

module unblock.changelog;

import std;

namespace
{
	void appendUtf8(std::string& out, std::uint32_t cp)
	{
		if (cp <= 0x7F)
			out.push_back(static_cast<char>(cp));
		else if (cp <= 0x7'FF)
		{
			out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		}
		else if (cp <= 0xFF'FF)
		{
			out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		}
		else
		{
			out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		}
	}

	bool isSpace(char c)
	{
		return c == ' ' || c == '\t' || c == '\n' || c == '\r';
	}

	std::uint32_t readHex4(std::string_view s, std::size_t pos)
	{
		std::uint32_t value = 0;
		for (std::size_t i = 0; i < 4 && pos + i < s.size(); ++i)
		{
			const char c   = s[pos + i];
			value		 <<= 4;
			if (c >= '0' && c <= '9')
				value |= static_cast<std::uint32_t>(c - '0');
			else if (c >= 'a' && c <= 'f')
				value |= static_cast<std::uint32_t>(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F')
				value |= static_cast<std::uint32_t>(c - 'A' + 10);
		}
		return value;
	}

	// Reads the JSON string starting at s[pos] == '"', unescaping it.
	std::string readJsonString(std::string_view s, std::size_t& pos)
	{
		std::string out;
		if (pos >= s.size() || s[pos] != '"')
			return out;

		++pos;
		while (pos < s.size())
		{
			const char c = s[pos++];
			if (c == '"')
				break;

			if (c != '\\' || pos >= s.size())
			{
				out.push_back(c);
				continue;
			}

			const char esc = s[pos++];
			switch (esc)
			{
			case 'n':
				out.push_back('\n');
				break;
			case 't':
				out.push_back('\t');
				break;
			case 'r':
				out.push_back('\r');
				break;
			case 'b':
				out.push_back('\b');
				break;
			case 'f':
				out.push_back('\f');
				break;
			case '/':
				out.push_back('/');
				break;
			case '\\':
				out.push_back('\\');
				break;
			case '"':
				out.push_back('"');
				break;
			case 'u':
			{
				std::uint32_t cp  = readHex4(s, pos);
				pos				 += 4;
				// Surrogate pair: combine into one code point.
				if (cp >= 0xD8'00 && cp <= 0xDB'FF && pos + 1 < s.size() && s[pos] == '\\' && s[pos + 1] == 'u')
				{
					std::uint32_t low = readHex4(s, pos + 2);
					if (low >= 0xDC'00 && low <= 0xDF'FF)
					{
						cp	 = 0x1'00'00 + ((cp - 0xD8'00) << 10) + (low - 0xDC'00);
						pos += 6;
					}
				}
				appendUtf8(out, cp);
				break;
			}
			default:
				out.push_back(esc);
				break;
			}
		}
		return out;
	}

	// Extracts a top-level string field from one release object.
	std::string extractField(std::string_view obj, std::string_view key)
	{
		const std::string pattern = "\"" + std::string{ key } + "\"";
		std::size_t		  pos	  = obj.find(pattern);
		if (pos == std::string_view::npos)
			return {};

		pos += pattern.size();
		while (pos < obj.size() && (isSpace(obj[pos]) || obj[pos] == ':'))
			++pos;

		return readJsonString(obj, pos);
	}

	// The headline block ends at the first horizontal rule (---, ***, ___) or
	// the first sub-heading (## / ###): the card keeps only what precedes it.
	bool isHeadlineCut(std::string_view line)
	{
		std::size_t i = 0;
		while (i < line.size() && (line[i] == ' ' || line[i] == '\t'))
			++i;

		const std::string_view trimmed = line.substr(i);
		if (trimmed.starts_with("##"))
			return true;

		if (trimmed.size() < 3)
			return false;

		const char mark = trimmed.front();
		if (mark != '-' && mark != '*' && mark != '_')
			return false;

		for (const char c : trimmed)
			if (c != mark && c != ' ')
				return false;

		return true;
	}

	// The release headline block, normalized: CRLF/CR -> LF, line-end spaces
	// trimmed, blank edges dropped. Only the "#" headline with its lead
	// paragraphs is kept - everything from the first horizontal rule or the
	// first "##" section onward stays on GitHub (a click on the card opens it).
	std::string cleanBody(std::string body)
	{
		std::string normalized;
		normalized.reserve(body.size() + 1);

		for (std::size_t i = 0; i < body.size(); ++i)
		{
			const char c = body[i];
			if (c == '\r')
			{
				normalized.push_back('\n');
				if (i + 1 < body.size() && body[i + 1] == '\n')
					++i;
			}
			else
				normalized.push_back(c);
		}

		std::string out;
		out.reserve(normalized.size());

		std::size_t start = 0;
		while (start <= normalized.size())
		{
			const std::size_t end  = normalized.find('\n', start);
			const std::size_t stop = end == std::string::npos ? normalized.size() : end;

			std::string_view line{ normalized.data() + start, stop - start };
			while (!line.empty() && (line.back() == ' ' || line.back() == '\t'))
				line.remove_suffix(1);

			if (isHeadlineCut(line))
				break;

			out.append(line);
			if (end == std::string::npos)
				break;

			out.push_back('\n');
			start = stop + 1;
		}

		while (!out.empty() && (out.front() == '\n' || out.front() == ' ' || out.front() == '\t'))
			out.erase(out.begin());
		while (!out.empty() && (out.back() == '\n' || out.back() == ' ' || out.back() == '\t'))
			out.pop_back();

		return out;
	}

	std::string escapeField(std::string_view value)
	{
		std::string out;
		out.reserve(value.size());
		for (const char c : value)
			if (c == '\\')
				out += "\\\\";
			else if (c == '\n')
				out += "\\n";
			else if (c == '\r')
				out += "\\r";
			else
				out.push_back(c);
		return out;
	}

	std::string unescapeField(std::string_view value)
	{
		std::string out;
		out.reserve(value.size());
		for (std::size_t i = 0; i < value.size(); ++i)
		{
			if (value[i] == '\\' && i + 1 < value.size())
			{
				const char n = value[++i];
				if (n == 'n')
					out.push_back('\n');
				else if (n == 'r')
					out.push_back('\r');
				else if (n == '\\')
					out.push_back('\\');
				else
					out.push_back(n);
			}
			else
				out.push_back(value[i]);
		}
		return out;
	}
}	 // namespace

std::vector<ChangelogEntry> parseReleases(std::string_view json, std::size_t limit)
{
	std::vector<ChangelogEntry> out;
	std::size_t					i = 0;

	while (i < json.size() && out.size() < limit)
	{
		const auto obj_start = json.find('{', i);
		if (obj_start == std::string_view::npos)
			break;

		// Find the matching closing brace, ignoring braces inside strings.
		std::size_t depth  = 0;
		std::size_t j	   = obj_start;
		bool		in_str = false;
		bool		esc	   = false;
		for (; j < json.size(); ++j)
		{
			const char c = json[j];
			if (in_str)
			{
				if (esc)
					esc = false;
				else if (c == '\\')
					esc = true;
				else if (c == '"')
					in_str = false;
				continue;
			}

			if (c == '"')
				in_str = true;
			else if (c == '{')
				++depth;
			else if (c == '}')
			{
				--depth;
				if (depth == 0)
					break;
			}
		}
		if (j >= json.size())
			break;

		const std::string_view obj = json.substr(obj_start, j - obj_start + 1);

		ChangelogEntry entry;
		entry.tag  = extractField(obj, "tag_name");
		entry.name = extractField(obj, "name");
		entry.date = extractField(obj, "published_at");
		entry.body = cleanBody(extractField(obj, "body"));

		if (!entry.tag.empty() || !entry.name.empty())
			out.push_back(std::move(entry));

		i = j + 1;
	}

	return out;
}

std::string serializeChangelog(std::int64_t saved_at_epoch, const std::vector<ChangelogEntry>& entries)
{
	std::string out = "saved_at=" + std::to_string(saved_at_epoch) + "\n";
	for (const auto& entry : entries)
	{
		out += "\n";
		out += "tag=" + escapeField(entry.tag) + "\n";
		out += "name=" + escapeField(entry.name) + "\n";
		out += "date=" + escapeField(entry.date) + "\n";
		out += "body=" + escapeField(entry.body) + "\n";
	}
	return out;
}

std::optional<std::pair<std::int64_t, std::vector<ChangelogEntry>>> parseChangelogCache(std::string_view text)
{
	std::int64_t saved_at  = 0;
	bool		 got_saved = false;

	std::vector<ChangelogEntry> entries;
	ChangelogEntry				current;
	bool						has_current = false;

	std::size_t pos = 0;
	while (pos <= text.size())
	{
		std::size_t end = text.find('\n', pos);
		if (end == std::string_view::npos)
			end = text.size();

		const std::string_view line = text.substr(pos, end - pos);
		pos							= end + 1;

		if (line.empty())
		{
			if (has_current)
			{
				entries.push_back(std::move(current));
				current		= {};
				has_current = false;
			}
		}
		else if (line.starts_with("saved_at="))
		{
			std::from_chars(line.data() + 9, line.data() + line.size(), saved_at);
			got_saved = true;
		}
		else if (line.starts_with("tag="))
		{
			current.tag = unescapeField(line.substr(4));
			has_current = true;
		}
		else if (line.starts_with("name="))
			current.name = unescapeField(line.substr(5));
		else if (line.starts_with("date="))
			current.date = unescapeField(line.substr(5));
		else if (line.starts_with("body="))
			current.body = unescapeField(line.substr(5));

		if (end == text.size())
			break;
	}

	if (has_current)
		entries.push_back(std::move(current));

	if (!got_saved)
		return std::nullopt;

	return std::make_pair(saved_at, std::move(entries));
}
