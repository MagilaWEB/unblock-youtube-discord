module;

#include "macros.hpp"

module core.file_system;

import std;
import core;
import core.concepts;
import core.debug;
import core.types;
import core.utils;

static const std::regex& r_section_name()
{
	static const std::regex regex{ R"(\[.*\](?:.*|\n))" };
	return regex;
}

static const std::regex& reg_equally()
{
	static const std::regex regex{ R"(=)" };
	return regex;
}

// NOLINTNEXTLINE(bugprone-exception-escape) - close() uses no-throw WinAPI + RAII lock
File::~File()
{
	close();
}

void File::forLine(std::function<bool(std::string)> fn)
{
	CRITICAL_SECTION_RAII(_lock);
	if (!isOpen())
	{
		if (_info_debug)
			Debug::warning("File [{}] not open!", _path_file.string().c_str());
		return;
	}

	if (_line_string.empty())
		return;

	for (auto& str : _line_string)
		if (fn(str))
			break;
}

void File::forLineSection(std::string_view section, std::function<bool(std::string&)> fn)
{
	CRITICAL_SECTION_RAII(_lock);

	if (!isOpen())
	{
		if (_info_debug)
			Debug::warning("File [{}] not open!", _path_file.string().c_str());
		return;
	}

	auto& list_string = _map_list_string[std::string{ section }];
	if (list_string.empty())
	{
		bool		start{ false };
		std::string name_section{ std::format("[{}]", section) };
		forLine(
			[&](std::string str)
			{
				if ((!start) && std::regex_match(str, r_section_name()) && str.contains(name_section))
				{
					start = true;
					return false;
				}

				if (!start)
					return false;

				if (std::regex_match(str, r_section_name()))
					return true;

				if (!str.empty())
					list_string.emplace_back(str);

				return false;
			}
		);

		if (start)
			_registerSectionOrder(section);
	}

	for (auto& str : list_string)
		if (fn(str))
			break;
}

bool File::replaceLine(std::string_view token, const std::vector<std::string>& block)
{
	CRITICAL_SECTION_RAII(_lock);

	const auto iter = std::ranges::find_if(_line_string, [token](const std::string& line) { return std::string_view{ line } == token; });
	if (iter == _line_string.end())
		return false;

	// erase() invalidates the passed iterator: the block goes to the position
	// erase() returns.
	_line_string.insert(_line_string.erase(iter), block.begin(), block.end());

	return true;
}

void File::forLineParametersSection(std::string_view section, std::function<bool(std::string key, std::string value)> fn)
{
	CRITICAL_SECTION_RAII(_lock);

	forLineSection(
		section,
		[this, section, fn](std::string str)
		{
			std::smatch para;
			if (std::regex_search(str, para, reg_equally()))
			{
				auto key = para.prefix().str();
				utils::trim(key);
				auto value = para.suffix().str();
				utils::trim(value);
				return fn(key, value);
			}

			Debug::warning(
				"Missing '=' separator in the [{}] file, [{}] section. Expected a line of the format [key=value], got [{}].",
				name().c_str(),
				section,
				str.c_str()
			);

			return false;
		}
	);
}

std::optional<u32> File::positionSection(std::string_view section)
{
	u32			position{ 0 };
	std::string name_section{ std::format("[{}]", section) };

	bool is_section{ false };

	forLine(
		[&](std::string str)
		{
			if (std::regex_match(str, r_section_name()))
			{
				position++;
				return is_section = str.contains(name_section);
			}

			return false;
		}
	);

	if (!is_section)
		return std::nullopt;

	return position;
}

template<concepts::ValidAll TypeReturn>
std::expected<TypeReturn, std::string> File::parameterSection(std::string_view section, std::string parameter)
{
	CRITICAL_SECTION_RAII(_lock);

	if (!isOpen())
	{
		if (_info_debug)
			Debug::warning("File [{}] not open!", _path_file.string().c_str());
		return Debug::strUnexpected("Parameter [{}] in section [{}] not found: the file is not open!", parameter, section);
	}

	std::optional<std::string> key_value{ std::nullopt };
	forLineParametersSection(
		section,
		[&key_value, parameter](std::string key, std::string value)
		{
			if (key == parameter)
			{
				key_value = value;
				return true;
			}

			return false;
		}
	);

	if (key_value && !key_value.value().empty())
	{
		using namespace concepts;
		if constexpr (ValidString<TypeReturn>)
		{
			if constexpr (ValidStringPtr<TypeReturn>)
				return key_value.value().c_str();
			else
				return key_value.value();
		}

		if constexpr (std::same_as<TypeReturn, bool>)
		{
			bool state;
			std::istringstream{ key_value.value() } >> std::boolalpha >> state;
			return state;
		}
		else if constexpr (ValidNumber<TypeReturn>)
		{
			TypeReturn state{};
			std::istringstream{ key_value.value() } >> state;
			return state;
		}
		else if constexpr (ValidIntegerUnsigned<TypeReturn>)
		{
			TypeReturn state{};
			std::istringstream{ key_value.value() } >> state;
			return state;
		}
		else if constexpr (ValidInteger<TypeReturn>)
		{
			TypeReturn state{};
			std::istringstream{ key_value.value() } >> state;
			return state;
		}
	}

	return Debug::strUnexpected("Parameter [{}] in section [{}] not found!", parameter, section);
}

template std::expected<std::string, std::string> File::parameterSection<std::string>(std::string_view section, std::string parameter);
template std::expected<cpcstr, std::string>		 File::parameterSection<cpcstr>(std::string_view section, std::string parameter);
template std::expected<pcstr, std::string>		 File::parameterSection<pcstr>(std::string_view section, std::string parameter);
template std::expected<bool, std::string>		 File::parameterSection<bool>(std::string_view section, std::string parameter);
template std::expected<float, std::string>		 File::parameterSection<float>(std::string_view section, std::string parameter);
template std::expected<s32, std::string>		 File::parameterSection<s32>(std::string_view section, std::string parameter);
template std::expected<u8, std::string>			 File::parameterSection<u8>(std::string_view section, std::string parameter);
template std::expected<u32, std::string>		 File::parameterSection<u32>(std::string_view section, std::string parameter);
template std::expected<u64, std::string>		 File::parameterSection<u64>(std::string_view section, std::string parameter);

void File::writeText(std::string_view str)
{
	CRITICAL_SECTION_RAII(_lock);

	if (!isOpen())
		_open_state = true;

	_is_write = true;

	_line_string.emplace_back(str);
}

void File::writeSectionParameter(std::string_view section, std::string parameter, std::string value_argument)
{
	CRITICAL_SECTION_RAII(_lock);

	if (!isOpen())
		_open_state = true;

	_is_write = true;

	// Empty value means the parameter must be deleted entirely, so empty
	// values never linger in the map (from reads or empty vector lists).
	if (auto trimmed = value_argument; utils::trim(trimmed), trimmed.empty())
	{
		if (_info_debug)
			Debug::warning("File [{}]: deleted [{}] from section [{}] (empty value)!", name(), parameter, section);
		// Populate the section cache, then drop the key. _normalize() rebuilds
		// the file lines without it (and drops the section if left empty).
		forLineSection(section, [](std::string&) { return false; });
		if (auto it = _map_list_string.find(std::string{ section }); it != _map_list_string.end())
		{
			std::erase_if(
				it->second,
				[&parameter](const std::string& str)
				{
					std::smatch para;
					if (std::regex_search(str, para, reg_equally()))
					{
						auto key = para.prefix().str();
						utils::trim(key);
						return key == parameter;
					}
					return false;
				}
			);
		}
		_normalize();
		return;
	}

	bool stopped{ false };
	forLineSection(
		section,
		[&stopped, parameter, value_argument](std::string& str)
		{
			std::smatch para;
			if (std::regex_search(str, para, reg_equally()))
			{
				auto key = para.prefix().str();
				utils::trim(key);

				if (key == parameter)
				{
					// Literal replacement: rebuilding the line as key + new value.
					// The existing value must NOT be used as a regex — values like
					// "a|b" or "1.2.3" are metacharacters and would corrupt the
					// line (and grow it on every write).
					str		= para.prefix().str() + "=" + value_argument;
					stopped = true;
					return true;
				}
			}

			return false;
		}
	);

	if (stopped)
		return;

	_map_list_string[std::string{ section }].emplace_back(std::format("{}={}", parameter, value_argument));
	_registerSectionOrder(section);
	_normalize();
}

std::expected<std::vector<std::string>, std::string> File::parameterSectionVector(std::string_view section, std::string parameter)
{
	auto result = parameterSection<std::string>(section, std::move(parameter));
	if (!result)
		return std::unexpected(result.error());

	std::vector<std::string> list;
	for (auto item_range : result.value() | std::views::split(';'))
	{
		const std::string_view item{ std::ranges::data(item_range), std::ranges::size(item_range) };
		if (!item.empty())
			list.emplace_back(item);
	}

	return list;
}

void File::writeSectionParameterVector(std::string_view section, std::string parameter, const std::vector<std::string>& values)
{
	writeSectionParameter(section, std::move(parameter), values | std::views::join_with(';') | std::ranges::to<std::string>());
}

std::string File::name() const
{
	return _path_file.filename().string();
}

std::filesystem::path File::getPath() const
{
	return _path_file;
}

size_t File::lineSize() const
{
	return _line_string.size();
}

bool File::isOpen() const
{
	return _open_state;
}

bool File::empty() const
{
	return _line_string.empty() && _map_list_string.empty();
}

void File::open()
{
	open(_path_file, "", true);
}

void File::open(std::filesystem::path file, std::string_view expansion, bool no_default_patch)
{
	CRITICAL_SECTION_RAII(_lock);
	_is_write = false;

	if (isOpen())
	{
		close();
		_is_write = false;
	}

	if (!no_default_patch)
		_path_file = (Core::get().currentPath() / file) += expansion;
	else
		_path_file = file += expansion;

	_stream.open(_path_file, std::ios::in);

	if (!_stream.is_open())
	{
		if (_info_debug)
			Debug::warning("File open fail [{}]!", _path_file.string().c_str());
		_open_state = false;
		_stream.close();
		return;
	}

	_line_string.clear();
	_map_list_string.clear();
	_section_order.clear();

	std::string str;
	while (getline(_stream, str))
		_line_string.emplace_back(str);

	_removeEmptyLine();

	_stream.close();

	_open_state = true;
}

void File::clear()
{
	CRITICAL_SECTION_RAII(_lock);

	_is_write = true;

	_line_string.clear();
	_map_list_string.clear();
	_section_order.clear();
}

void File::save()
{
	if (!_is_write)
		return;

	_stream.open(_path_file, std::ios::out | std::ios::binary);

	_normalize();

	_removeEmptyLine();

	for (auto& _string : _line_string)
		_stream << _string << '\n';
	_stream.close();

	_is_write = false;
}

void File::close()
{
	CRITICAL_SECTION_RAII(_lock);
	if (_open_state)
		save();

	_open_state = false;
	clear();
}

void File::_normalize()
{
	// WriteText-only files (no sections) are not touched.
	if (_map_list_string.empty())
		return;

	struct SectionLines
	{
		std::vector<std::string> lines;				  // parameters (for untouched sections)
		bool					 touched{ false };	  // present in _map_list_string
		bool					 in_file{ false };	  // found in _line_string
	};

	std::map<std::string, SectionLines> sections;
	std::vector<std::string>			order;

	// 1. Collect current sections from _line_string in file order and their untouched lines.
	std::string current;
	for (auto& line : _line_string)
	{
		std::smatch m;
		if (std::regex_search(line, m, r_section_name()))
		{
			auto header = m.str();
			auto close	= header.find(']');
			auto name	= (close == std::string::npos) ? header : header.substr(1, close - 1);

			if (!sections.contains(name))
			{
				order.push_back(name);
				sections[name].in_file = true;
			}
			current = name;
			continue;
		}

		if ((!current.empty()) && (!line.empty()) && (!sections[current].touched))
			sections[current].lines.push_back(line);
	}

	// 2. Modified sections take their values from the map (map wins), the rest keep file lines.
	for (auto& [section, list_string] : _map_list_string)
	{
		auto& entry	  = sections[section];
		entry.touched = true;
		entry.lines.clear();
		entry.lines.reserve(list_string.size());
		for (auto& str : list_string)
			entry.lines.push_back(str);
	}

	// 3. New sections (not present in the file yet) are appended in creation order.
	for (auto& section : _section_order)
		if ((!sections[section].in_file) && std::find(order.begin(), order.end(), section) == order.end())
			order.push_back(section);

	// Fallback: map sections that ended up outside the creation order (to avoid data loss).
	for (auto& [section, list_string] : _map_list_string)
		if ((!sections[section].in_file) && std::find(order.begin(), order.end(), section) == order.end())
			order.push_back(section);

	// 4. Rebuild _line_string: no empty sections, blank line as separator.
	_line_string.clear();
	for (auto& section : order)
	{
		auto& entry = sections[section];

		// Drop parameters with an empty value (key=) — those are not written to the config.
		std::vector<std::string> final_lines;
		final_lines.reserve(entry.lines.size());
		for (auto& line : entry.lines)
		{
			if (auto eq = line.find('='); eq != std::string::npos)
			{
				auto value = line.substr(eq + 1);
				utils::trim(value);
				if (value.empty())
					continue;
			}
			final_lines.push_back(std::move(line));
		}

		if (final_lines.empty())
			continue;

		_line_string.emplace_back(std::format("[{}]", section));
		for (auto& line : final_lines)
			_line_string.emplace_back(std::move(line));
		_line_string.emplace_back("");
	}

	// Drop the trailing blank separator after the last section.
	while ((!_line_string.empty()) && _line_string.back().empty())
		_line_string.pop_back();
}

void File::_registerSectionOrder(std::string_view section)
{
	auto name = std::string{ section };
	if (!std::ranges::contains(_section_order, name))
		_section_order.push_back(std::move(name));
}

void File::_removeEmptyLine()
{
	bool front{ true };
	u32	 empty_line{ 0 };
	std::erase_if(
		_line_string,
		[&front, &empty_line](const std::string& str)
		{
			if (front && str.empty())
				return true;
			if (front)
				front = false;

			if (!front && str.empty())
				empty_line++;
			else
				empty_line = 0;

			if (empty_line > 1)
				return true;

			return false;
		}
	);

	for (auto& str : _line_string)
		utils::trim(str);
}
