module unblock.http_load_content;

import std;
import core.debug;
import core.types;
import ext.curl;

HttpsLoad::HttpsLoad(std::string_view url)
{
	_curl = curl_easy_init();

	_url = url;

	curl_easy_setopt(_curl, CURLOPT_URL, _url.c_str());
	curl_easy_setopt(_curl, CURLOPT_FOLLOWLOCATION, 1L);
}

HttpsLoad::~HttpsLoad()
{
	if (_curl)
		curl_easy_cleanup(_curl);
}

static int ProgressCallback(std::atomic<float>* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t /*ultotal*/, curl_off_t /*ulnow*/)
{
	if (dltotal > 0)
		clientp->store(static_cast<float>(dlnow) / static_cast<float>(dltotal) * 100.F);

	return CURLE_OK;
}

static size_t WriteCallback(void* contents, size_t size, size_t nmemb, std::string* userp)
{
	userp->append(static_cast<char*>(contents), size * nmemb);
	return size * nmemb;
}

std::vector<std::string> HttpsLoad::run()
{
	if (!_curl)
		return {};

	// Reset per-request state: a reused handle must not report stale data.
	_string_buffer.clear();
	_effective_url.clear();
	_code_result = 0;
	_progress	 = 0.f;

	curl_easy_setopt(_curl, CURLOPT_HTTPGET, 1L);
	curl_easy_setopt(_curl, CURLOPT_SSL_VERIFYPEER, 0L);
	curl_easy_setopt(_curl, CURLOPT_TIMEOUT, 20L);
	// Explicit headers: GitHub's API rejects a request without a User-Agent and
	// prefers the JSON media type. Harmless for the release-check requests.
	curl_easy_setopt(_curl, CURLOPT_USERAGENT, "unblock-app");
	curl_slist* headers = nullptr;
	headers				= curl_slist_append(headers, "Accept: application/vnd.github+json");
	curl_easy_setopt(_curl, CURLOPT_HTTPHEADER, headers);
	curl_easy_setopt(_curl, CURLOPT_WRITEFUNCTION, WriteCallback);
	curl_easy_setopt(_curl, CURLOPT_WRITEDATA, &_string_buffer);
	curl_easy_setopt(_curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(_curl, CURLOPT_XFERINFOFUNCTION, ProgressCallback);
	curl_easy_setopt(_curl, CURLOPT_XFERINFODATA, &_progress);

	const auto perform = curl_easy_perform(_curl);
	curl_slist_free_all(headers);

	if (perform != CURLcode::CURLE_OK)
	{
		Debug::warning("Couldn't get url[{}].", _url);
		return {};
	}

	curl_easy_getinfo(_curl, CURLINFO_RESPONSE_CODE, &_code_result);

	char* effective_url{ nullptr };
	if (curl_easy_getinfo(_curl, CURLINFO_EFFECTIVE_URL, &effective_url) == CURLE_OK && effective_url)
		_effective_url = effective_url;

	std::vector<std::string> _line_content{};

	std::stringstream stream{ _string_buffer };
	std::string		  line;
	while (std::getline(stream, line, '\n'))
		_line_content.push_back(line);

	return _line_content;
}

static size_t writeFile(void* ptr, size_t size, size_t nmemb, void* stream)
{
	std::fstream* file	  = static_cast<std::fstream*>(stream);
	size_t		  written = size * nmemb;
	file->write(static_cast<char*>(ptr), static_cast<std::streamsize>(written));
	return written;
}

bool HttpsLoad::runToFile(std::filesystem::path path)
{
	if (!_curl)
		return false;

	// Reset per-request state so a reused handle (static update loader)
	// never reports the previous download's code/progress.
	_code_result = 0;
	_progress	 = 0.f;

	std::error_code dir_ec;
	std::filesystem::create_directories(path.parent_path(), dir_ec);

	std::fstream file;
	file.open(path, std::ios::out | std::ios::binary | std::ios::trunc);
	if (!file.is_open())
	{
		Debug::warning("Couldn't open file[{}] for download.", path.string());
		return false;
	}

	curl_easy_setopt(_curl, CURLOPT_HTTPGET, 1L);
	curl_easy_setopt(_curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(_curl, CURLOPT_SSL_VERIFYPEER, 0L);
	curl_easy_setopt(_curl, CURLOPT_CONNECTTIMEOUT, 30L);
	curl_easy_setopt(_curl, CURLOPT_TIMEOUT, 300L);
	curl_easy_setopt(_curl, CURLOPT_WRITEFUNCTION, writeFile);
	curl_easy_setopt(_curl, CURLOPT_WRITEDATA, &file);
	curl_easy_setopt(_curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(_curl, CURLOPT_XFERINFOFUNCTION, ProgressCallback);
	curl_easy_setopt(_curl, CURLOPT_XFERINFODATA, &_progress);

	if (curl_easy_perform(_curl) != CURLcode::CURLE_OK)
	{
		Debug::warning("Couldn't get url[{}].", _url);
		file.close();
		std::error_code remove_ec;
		std::filesystem::remove(path, remove_ec);
		return false;
	}

	curl_easy_getinfo(_curl, CURLINFO_RESPONSE_CODE, &_code_result);

	file.close();

	if (_code_result != 200)
	{
		std::error_code remove_ec;
		std::filesystem::remove(path, remove_ec);
		return false;
	}

	std::error_code size_ec;
	if (!std::filesystem::exists(path, size_ec) || std::filesystem::file_size(path, size_ec) == 0)
	{
		Debug::warning("Downloaded file[{}] is empty.", path.string());
		return false;
	}

	return true;
}

u32 HttpsLoad::codeResult() const
{
	return _code_result;
}

std::string HttpsLoad::effectiveUrl() const
{
	return _effective_url;
}

float HttpsLoad::progress() const
{
	return _progress;
}
