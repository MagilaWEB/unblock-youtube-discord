module;

#include "../core/macros.hpp"

module unblock.strategies_zapret2;

import std;
import core;
import core.debug;
import core.types;

StrategiesZapret2::StrategiesZapret2()
{
	_file_lua_init.open(Core::get().configsPath() / "lua_init", ".config", true);
	_file_fake_bin_config.open(Core::get().configsPath() / "fake_bin", ".config", true);

	_file_fake_bin_config.forLineParametersSection(
		"FAKE",
		[this](std::string_view key, std::string_view value)
		{
			const auto path_file = Core::get().binariesPath() / "fake" / value;
			ASSERT_ARGS(std::filesystem::exists(path_file), "The [{}] file does not exist!", path_file.string());

			auto& fake = _fake_bin_params[std::string{ key }];
			fake.file  = path_file.string();
			return false;
		}
	);

	_file_fake_bin_config.close();
}

void StrategiesZapret2::_uploadStrategies()
{
	_uploadFromGenerator();

	_init_lua_to_zapret();
	_blob_init_to_zapret();
	_applyWssizeGlobalOptions();

	_normalizeStrategyFinal();
}

void StrategiesZapret2::_saveStrategies(std::string_view str)
{
	if (_ignoringLineStrategy(str))
		return;

	StrategyConfigBase::_saveStrategies(str);

	_getAllPorts(_strategy_dpi.back());
}

void StrategiesZapret2::_init_lua_to_zapret()
{
	static const std::filesystem::path _lua_dir{ Core::get().binariesPath() / "lua" };

	auto iter = [this] { return std::ranges::find(_strategy_dpi, "%INIT_LUA%"); };
	if (iter() != _strategy_dpi.end())
	{
		for (auto& line : _file_lua_init)
			_strategy_dpi.insert(iter(), "--lua-init=@\"" + (_lua_dir / line).string() + "\"");

		_strategy_dpi.erase(iter());
	}
}

void StrategiesZapret2::_blob_init_to_zapret()
{
	auto iter = [this] { return std::ranges::find(_strategy_dpi, "%INIT_BLOB%"); };
	if (iter() != _strategy_dpi.end())
	{
		for (auto& [key, data] : _fake_bin_params)
			if (data.init)
				data.init = false;

		static const std::regex pattern{ R"(:blob=([^:]+)|:seqovl_pattern=([^:]+)|:pattern=([^:]+))" };

		// Scan the assembled lines, not the raw config file: the shared
		// templates (%TEMPLATES_*) are spliced in by the generator, and a blob
		// used only inside one of them (VOICE_PRE in the voice template) would
		// otherwise never be registered.
		auto& file_strategy = _strategy_dpi;
		for (auto& line : file_strategy)
		{
			for (auto& [key, data] : _fake_bin_params)
			{
				if (!data.init)
				{
					std::smatch match;
					if (std::regex_search(line, match, pattern))
						for (auto i : std::ranges::iota_view(1U, match.size()))
							if (match[i].str() == key)
								data.init = true;
				}
			}
		}

		for (auto& [key, data] : _fake_bin_params)
			if (data.init)
				_strategy_dpi.insert(iter(), "--blob=" + key + ":@\"" + data.file + "\"");

		for (auto& line : file_strategy)
		{
			std::smatch match;
			if (std::regex_search(line, match, pattern))
			{
				constexpr std::string_view fake_default[]{ "fake_default_tls", "fake_default_http", "fake_default_udp", "fake_default_quic" };
				for (auto i : std::ranges::iota_view(1U, match.size()))
				{
					auto key_fake = match[i].str();

					if (std::ranges::find(fake_default, key_fake) != std::end(fake_default))
						continue;

					if (_fake_bin_params.contains(key_fake))
						continue;

					auto find_blob_base = std::format("--blob={}", key_fake);
					auto is_it			= std::ranges::find_if(
						_strategy_dpi,
						[match, &find_blob_base](const std::string& line_str) { return line_str.contains(find_blob_base); }
					);

					if (is_it == _strategy_dpi.end())
					{
						Debug::warning(
							"The blob {} key does not exist in unblock, register it in the fake_bin.config config or use the existing ones."
							"The strategy string is [{}].",
							key_fake,
							line
						);
					}
				}
			}
		}

		_strategy_dpi.erase(iter());
	}
}

void StrategiesZapret2::_applyWssizeGlobalOptions()
{
	bool has_wssize_fixer = false;
	bool has_wssize		  = false;

	for (const auto& line : _strategy_dpi)
	{
		const std::string_view line_view{ line };
		for (auto pos = line_view.find("--lua-desync="); pos != std::string_view::npos; pos = line_view.find("--lua-desync=", pos + 1))
		{
			const auto name_begin = pos + std::string_view{ "--lua-desync=" }.size();
			const auto name_end	  = line_view.find(':', name_begin);
			const auto name		  = line_view.substr(name_begin, name_end == std::string_view::npos ? std::string_view::npos : name_end - name_begin);

			if (name == "wssize_fixer")
				has_wssize_fixer = true;
			else if (name == "wssize")
				has_wssize = true;
		}
	}

	if (!has_wssize_fixer && !has_wssize)
		return;

	auto has_option = [this](std::string_view option)
	{ return std::ranges::any_of(_strategy_dpi, [option](const std::string& line) { return line.starts_with(option); }); };

	// A requirement must win over a conflicting explicit value in a config
	// (--wf-tcp-empty=0 / --ipcache-hostname=0); rewrite that line in place so
	// the global ordering does not change and the last option cannot win.
	auto ensure_enabled = [this](std::string_view option, std::string_view required)
	{
		for (auto& line : _strategy_dpi)
		{
			if (line == option || line.starts_with(std::string{ option } + "="))
			{
				line = required;
				return false;
			}
		}
		return true;
	};

	std::vector<std::string> global_lines;
	if (has_wssize_fixer && ensure_enabled("--wf-tcp-empty", "--wf-tcp-empty=1"))
		global_lines.emplace_back("--wf-tcp-empty=1");
	if (ensure_enabled("--ipcache-hostname", "--ipcache-hostname=1"))
		global_lines.emplace_back("--ipcache-hostname=1");
	if (!has_option("--ipcache-lifetime"))
		global_lines.emplace_back("--ipcache-lifetime=8400");

	if (global_lines.empty())
		return;

	// phase-zero wssize and wssize_fixer with hostlists need ipcache-hostname to map
	// the connection to a hostlist; on Windows wssize_fixer must still see the
	// empty ACKs until the end of TCP, which --wf-tcp-empty=1 keeps in the flow.
	const auto after_ctrack = std::ranges::find(_strategy_dpi, "--ctrack-disable=0");
	_strategy_dpi.insert(after_ctrack == _strategy_dpi.end() ? _strategy_dpi.begin() : after_ctrack + 1, global_lines.begin(), global_lines.end());
}

void StrategiesZapret2::_normalizeFinalLine(std::string& line)
{
	// Service port macros (%DiscordPort%, %DiscordPortUPD%, %GamePort%, ...)
	// must be expanded BEFORE the leftover-macro sweep: without this the
	// --wf-* whitelists silently lost every service port, so winws2 never
	// intercepted the voice/game traffic at all.
	_getAllPorts(line);

	static const std::regex port_vars{ R"(%[^%]+%)" };
	line = std::regex_replace(line, port_vars, "");

	_normalizeStrategyString(line);
}

void StrategiesZapret2::_normalizeStrategyFinal()
{
	_numbering_active = false;
	_strategy_index	  = 0;

	for (auto& line : _strategy_dpi)
	{
		_luaDesyncNumberStrategy(line);
		_normalizeFinalLine(line);
	}

	std::erase_if(_strategy_dpi, [](const std::string& line) { return line.empty(); });

	if (_strategy_dpi.empty())
	{
		Debug::error("strategy dpi empty");
		return;
	}

	while (_strategy_dpi.back().starts_with("--new"))
		_strategy_dpi.pop_back();

	_dumpStrategyArgs();
}

void StrategiesZapret2::_luaDesyncNumberStrategy(std::string& str)
{
	constexpr std::string_view maker_start_strategy[]{ "--lua-desync=circular", "--lua-desync=auto_strategy" };
	static const std::regex	   reg_manual_strategy{ ":strategy=(\\d+)" };

	if (!_numbering_active)
	{
		for (auto marker : maker_start_strategy)
		{
			if (str.starts_with(marker))
			{
				_numbering_active = true;
				return;
			}
		}

		return;
	}

	if (str.empty() || str.starts_with("\n"))
		return;

	if (str.contains("--new"))
	{
		_numbering_active = false;
		_strategy_index	  = 0;
		return;
	}

	if (!str.starts_with("--lua-desync"))
		return;

	// manual numbering is respected: the counter follows the highest explicit number,
	// auto numbers continue after it without collisions. several instances may share
	// the same number - that is a composite strategy
	std::smatch manual;
	if (std::regex_search(str, manual, reg_manual_strategy))
	{
		const std::string digits = manual[1].str();

		if (u32 number = 0; std::from_chars(digits.data(), digits.data() + digits.size(), number).ec == std::errc{})
		{
			if (number < _strategy_index)
				Debug::warning("manual strategy={} is lower than the counter {} in the line [{}]", number, _strategy_index, str);
			else
				_strategy_index = number;
		}
	}
	else if (!str.contains(":final"))
	{
		_strategy_index++;
		str.append(std::format(":strategy={}", _strategy_index));
	}
}
