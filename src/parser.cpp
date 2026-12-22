/*
*  Copyright 2021 Ivan Ryabov
*
*  Licensed under the Apache License, Version 2.0 (the "License");
*  you may not use this file except in compliance with the License.
*  You may obtain a copy of the License at
*
*      http://www.apache.org/licenses/LICENSE-2.0
*
*  Unless required by applicable law or agreed to in writing, software
*  distributed under the License is distributed on an "AS IS" BASIS,
*  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
*  See the License for the specific language governing permissions and
*  limitations under the License.
*/
#include "kvic/kvic.hpp"

#include <solace/errorDomain.hpp>
#include <solace/string.hpp>


using namespace kvic;
using Solace::none;
using Solace::Optional;
using Solace::StringLiteral;
using Solace::StringView;


namespace /* anonymous */ {

struct ConfigErrorDomain final : public Solace::ErrorDomain {

	StringView name() const noexcept override { return "config"; }

	Solace::String message(int errorCode) const noexcept override {
		return Solace::makeString(codeToMessage(static_cast<ConfigError>(errorCode)));
	}

	static StringLiteral codeToMessage(ConfigError code) noexcept {
		switch (code) {
		case ConfigError::MissingSeparator:	return "record has no key-value separator";
		case ConfigError::NoSuchKey:		return "no such key";
		case ConfigError::BufferTooSmall:	return "config does not fit into the buffer";
		}

		return "unknown error";
	}
};

ConfigErrorDomain configErrorDomain{};

auto const configErrorDomainRegistration = Solace::registerErrorDomain(ErrorCategory, configErrorDomain);


/// Offset of the separator in the text. An empty separator is never found.
Optional<StringView::size_type>
find(StringView text, StringView separator) noexcept {
	if (separator.empty()) {
		return none;
	}

	return text.indexOf(separator);
}


/// What the next record of a text is.
enum class RecordKind {
	End,  ///< There are no more records.
	Entry,  ///< A key-value record.
	Malformed,  ///< A record without a key-value separator.
};

struct Record {
	RecordKind	kind{RecordKind::End};
	Entry		entry;
	StringView	rest;  ///< The text after the record.
};


/// Find the next key-value record, skipping empty and comment-only records and records with an empty key.
Record
nextRecord(StringView text, Syntax const& syntax) noexcept {
	while (!text.empty()) {
		auto const recordEnd = find(text, syntax.recordsSeparator);
		auto const record = recordEnd ? text.substring(0, *recordEnd) : text;
		text = recordEnd ? text.substring(*recordEnd + syntax.recordsSeparator.size()) : StringView{};

		// A comment runs from its separator to the end of the record.
		auto const commentStart = find(record, syntax.commentLineSeparator);
		auto const content = commentStart ? record.substring(0, *commentStart) : record;
		if (content.trim().empty()) {
			continue;
		}

		auto const separator = find(content, syntax.keyValueSeparator);
		if (!separator) {
			return {RecordKind::Malformed, Entry{}, text};
		}

		auto const key = content.substring(0, *separator).trim();
		if (key.empty()) {
			continue;
		}

		auto const value = content.substring(*separator + syntax.keyValueSeparator.size()).trim();
		return {RecordKind::Entry, Entry{key, value}, text};
	}

	return {RecordKind::End, Entry{}, StringView{}};
}

}  // anonymous namespace


Error
kvic::makeConfigError(ConfigError code, StringView tag) noexcept {
	return Error{ErrorCategory, static_cast<int>(code), tag};
}


Config::Iterator::Iterator(StringView text, Syntax syntax) noexcept
	: _rest{text}
	, _syntax{syntax}
	, _atEnd{false}
{
	++(*this);
}


Config::Iterator&
Config::Iterator::operator++ () noexcept {
	auto const record = nextRecord(_rest, _syntax);
	// A config is validated when parsed, so a malformed record is not expected here.
	_atEnd = (record.kind != RecordKind::Entry);
	_entry = _atEnd ? Entry{} : record.entry;
	_rest = record.rest;

	return *this;
}


Solace::uint32
Config::size() const noexcept {
	Solace::uint32 count = 0;
	for (auto i = begin(); i != end(); ++i) {
		count += 1;
	}

	return count;
}


Optional<StringView>
Config::get(StringView key) const noexcept {
	Optional<StringView> result;
	for (auto const& entry : *this) {
		if (entry.key == key) {
			result = entry.value;
		}
	}

	return result;
}


Result<Config>
kvic::parseConfig(StringView text, Syntax syntax) noexcept {
	auto record = nextRecord(text, syntax);
	while (record.kind == RecordKind::Entry) {
		record = nextRecord(record.rest, syntax);
	}

	if (record.kind == RecordKind::Malformed) {
		return makeConfigError(ConfigError::MissingSeparator, "parseConfig");
	}

	return Config{text, syntax};
}
