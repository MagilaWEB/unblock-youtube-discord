#include <catch2/catch_test_macros.hpp>

import std;
import core.utils;

TEST_CASE("utils::isUtf8 empty string", "[utils][utf8]")
{
	CHECK(utils::isUtf8(""));
}

TEST_CASE("utils::isUtf8 plain ASCII", "[utils][utf8]")
{
	CHECK(utils::isUtf8("Hello, World!"));
}

TEST_CASE("utils::isUtf8 Russian text", "[utils][utf8]")
{
	CHECK(utils::isUtf8("Привет, мир!"));
}

TEST_CASE("utils::isUtf8 2-byte sequence", "[utils][utf8]")
{
	CHECK(utils::isUtf8("\xC3\xA9"));
}

TEST_CASE("utils::isUtf8 3-byte sequence", "[utils][utf8]")
{
	CHECK(utils::isUtf8("\xE0\xA0\x80"));
}

TEST_CASE("utils::isUtf8 4-byte sequence", "[utils][utf8]")
{
	CHECK(utils::isUtf8("\xF0\x9F\x98\x80"));
}

TEST_CASE("utils::isUtf8 invalid stray continuation byte", "[utils][utf8]")
{
	CHECK_FALSE(utils::isUtf8("\x80"));
}

TEST_CASE("utils::isUtf8 invalid missing continuation", "[utils][utf8]")
{
	CHECK_FALSE(utils::isUtf8("\xC3"));
}

TEST_CASE("utils::isUtf8 invalid 0xFE byte", "[utils][utf8]")
{
	CHECK_FALSE(utils::isUtf8("\xFE"));
}

TEST_CASE("utils::isUtf8 mixed valid and invalid", "[utils][utf8]")
{
	CHECK_FALSE(utils::isUtf8("abc\x80xyz"));
}

TEST_CASE("utils::utf8ToCp1251 ASCII passthrough", "[utils][cp1251]")
{
	CHECK(utils::utf8ToCp1251("Hello") == "Hello");
}

TEST_CASE("utils::utf8ToCp1251 Russian", "[utils][cp1251]")
{
	auto result = utils::utf8ToCp1251("Привет");
	CHECK_FALSE(result.empty());
	CHECK_FALSE(result == "Привет");
}

TEST_CASE("utils::utf8ToCp1251 non-UTF8 returns input", "[utils][cp1251]")
{
	CHECK(utils::utf8ToCp1251("\x80\x81\x82") == "\x80\x81\x82");
}

TEST_CASE("utils::utf8ToUtf16 empty", "[utils][utf16]")
{
	CHECK(utils::utf8ToUtf16("").empty());
}

TEST_CASE("utils::utf8ToUtf16 ASCII", "[utils][utf16]")
{
	CHECK(utils::utf8ToUtf16("Hello") == L"Hello");
}

TEST_CASE("utils::utf8ToUtf16 Russian", "[utils][utf16]")
{
	auto result = utils::utf8ToUtf16("Привет");
	CHECK_FALSE(result.empty());
	CHECK(result.size() == 6);
}

TEST_CASE("utils::ltrim removes leading spaces", "[utils][trim]")
{
	std::string s = "  hello";
	utils::ltrim(s);
	CHECK(s == "hello");
}

TEST_CASE("utils::ltrim removes leading tabs", "[utils][trim]")
{
	std::string s = "\t\thello";
	utils::ltrim(s);
	CHECK(s == "hello");
}

TEST_CASE("utils::ltrim no-op when no leading whitespace", "[utils][trim]")
{
	std::string s = "hello";
	utils::ltrim(s);
	CHECK(s == "hello");
}

TEST_CASE("utils::rtrim removes trailing spaces", "[utils][trim]")
{
	std::string s = "hello  ";
	utils::rtrim(s);
	CHECK(s == "hello");
}

TEST_CASE("utils::rtrim removes trailing tabs", "[utils][trim]")
{
	std::string s = "hello\t\t";
	utils::rtrim(s);
	CHECK(s == "hello");
}

TEST_CASE("utils::rtrim no-op when no trailing whitespace", "[utils][trim]")
{
	std::string s = "hello";
	utils::rtrim(s);
	CHECK(s == "hello");
}

TEST_CASE("utils::trim removes both sides", "[utils][trim]")
{
	std::string s = "  hello  ";
	utils::trim(s);
	CHECK(s == "hello");
}

TEST_CASE("utils::trim all whitespace", "[utils][trim]")
{
	std::string s = "   \t   ";
	utils::trim(s);
	CHECK(s.empty());
}

TEST_CASE("utils::trim empty string", "[utils][trim]")
{
	std::string s;
	utils::trim(s);
	CHECK(s.empty());
}

TEST_CASE("utils::isValidHostName valid domains", "[utils][host]")
{
	CHECK(utils::isValidHostName("example.com"));
	CHECK(utils::isValidHostName("www.example.com"));
	CHECK(utils::isValidHostName("sub.domain.example.com"));
	CHECK(utils::isValidHostName("a"));
	CHECK(utils::isValidHostName("xn--80aswg.xn--p1ai"));
}

TEST_CASE("utils::isValidHostNamePort valid values", "[utils][host]")
{
	CHECK(utils::isValidHostNamePort("example.com"));
	CHECK(utils::isValidHostNamePort("example.com:8080"));
	CHECK(utils::isValidHostNamePort("1.2.3.4"));
	CHECK_FALSE(utils::isValidHostName("example.com:8080"));
}

TEST_CASE("utils::isValidHostName invalid values", "[utils][host]")
{
	CHECK_FALSE(utils::isValidHostName(""));
	CHECK_FALSE(utils::isValidHostName(" example.com"));
	CHECK_FALSE(utils::isValidHostName("example.com "));
	CHECK_FALSE(utils::isValidHostName("-example.com"));
	CHECK_FALSE(utils::isValidHostName("exa mple.com"));
}

TEST_CASE("utils::isValidHostNamePort invalid values", "[utils][host]")
{
	CHECK_FALSE(utils::isValidHostNamePort(""));
	CHECK_FALSE(utils::isValidHostNamePort(" example.com"));
	CHECK_FALSE(utils::isValidHostNamePort("example.com "));
	CHECK_FALSE(utils::isValidHostNamePort("-example.com"));
	CHECK_FALSE(utils::isValidHostNamePort("example.com:abc"));
	CHECK_FALSE(utils::isValidHostNamePort("example.com:123456"));
	CHECK_FALSE(utils::isValidHostNamePort("exa mple.com"));
}

TEST_CASE("utils::isValidNetwork valid IPv4", "[utils][network]")
{
	CHECK(utils::isValidNetwork("1.2.3.4"));
	CHECK(utils::isValidNetwork("255.255.255.255"));
	CHECK(utils::isValidNetwork("1.2.3.0/24"));
	CHECK(utils::isValidNetwork("0.0.0.0/0"));
	CHECK(utils::isValidNetwork("192.168.0.0/16"));
}

TEST_CASE("utils::isValidNetwork invalid IPv4", "[utils][network]")
{
	CHECK_FALSE(utils::isValidNetwork(""));
	CHECK_FALSE(utils::isValidNetwork("1.2.3"));
	CHECK_FALSE(utils::isValidNetwork("1.2.3.4.5"));
	CHECK_FALSE(utils::isValidNetwork("1.2.3.256"));
	CHECK_FALSE(utils::isValidNetwork("1.2.3.4/33"));
	CHECK_FALSE(utils::isValidNetwork("1.2.3.4/"));
	CHECK_FALSE(utils::isValidNetwork("a.b.c.d"));
}

TEST_CASE("utils::isValidNetwork valid IPv6", "[utils][network]")
{
	CHECK(utils::isValidNetwork("::1"));
	CHECK(utils::isValidNetwork("::"));
	CHECK(utils::isValidNetwork("2001:db8::1"));
	CHECK(utils::isValidNetwork("fe80::/10"));
	CHECK(utils::isValidNetwork("2001:db8::1/128"));
	CHECK(utils::isValidNetwork("1:2:3:4:5:6:7:8"));
}

TEST_CASE("utils::isValidNetwork invalid IPv6", "[utils][network]")
{
	CHECK_FALSE(utils::isValidNetwork("1::2::3"));
	CHECK_FALSE(utils::isValidNetwork("2001:db8:::1"));
	CHECK_FALSE(utils::isValidNetwork("gggg::1"));
	CHECK_FALSE(utils::isValidNetwork("::1/129"));
	CHECK_FALSE(utils::isValidNetwork("1:2:3:4:5:6:7:8:9"));
	CHECK_FALSE(utils::isValidNetwork("1:2:3"));
	CHECK_FALSE(utils::isValidNetwork(":1"));
	CHECK_FALSE(utils::isValidNetwork("1:"));
}

TEST_CASE("utils::isTemporaryPath: temp root and WinRAR preview folders", "[utils][path]")
{
	const std::filesystem::path temp_root = R"(C:\Users\user\AppData\Local\Temp)";

	CHECK(utils::isTemporaryPath(temp_root / "Rar$EXa11904.20655.rartemp" / "unblock", temp_root));
	CHECK(utils::isTemporaryPath(temp_root / "unblock", temp_root));
	CHECK(utils::isTemporaryPath(temp_root / "unblock", temp_root / ""));
	CHECK(utils::isTemporaryPath(R"(D:\Rar$DIa1234.5678\unblock)", temp_root));

	CHECK_FALSE(utils::isTemporaryPath(R"(C:\unblock)", temp_root));
	// A plain "temp" component is a normal permanent folder, not %TEMP%.
	CHECK_FALSE(utils::isTemporaryPath(R"(C:\temp\unblock)", temp_root));
	// Prefix matching must stop at a path component boundary.
	CHECK_FALSE(utils::isTemporaryPath(R"(C:\Users\user\AppData\Local\Temporary\unblock)", temp_root));
}

TEST_CASE("utils::isTemporaryPath: comparison is case-insensitive", "[utils][path]")
{
	const std::filesystem::path temp_root = R"(C:\Users\User\AppData\Local\Temp)";

	CHECK(utils::isTemporaryPath(R"(c:\users\user\appdata\local\temp\unblock)", temp_root));
	CHECK(utils::isTemporaryPath(R"(C:\unblock\RAR$EXa1.2)", temp_root));
}
