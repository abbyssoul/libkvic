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

#include <algorithm>
#include <cstring>
#include <utility>  // std::to_underlying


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
		case ConfigError::EmptyKey: return "empty key";
		case ConfigError::DuplicateKey: return "duplicate key";
		case ConfigError::IndexFull: return "config index is full";
		case ConfigError::NoSuchKey:		return "no such key";
		case ConfigError::BufferTooSmall:	return "config does not fit into the buffer";
		}

		return "unknown error";
	}
};

ConfigErrorDomain configErrorDomain{};

auto const configErrorDomainRegistration = Solace::registerErrorDomain(ErrorCategory, configErrorDomain);


enum class RecordKind { Ignored, Entry, EmptyKey, Malformed };

struct Record {
	RecordKind kind{RecordKind::Ignored};
	Entry	   entry;
	StringView rest;
};


/// Consume exactly one physical record. Empty separators never match.
Record
nextRecord(StringView text, Syntax const& syntax) noexcept {
	auto const recordEnd = text.indexOf(syntax.recordsSeparator);
	auto const record	 = recordEnd ? text.substring(0, *recordEnd) : text;
	auto const rest		 = recordEnd ? text.substring(*recordEnd + syntax.recordsSeparator.size()) : StringView{};

	auto const commentStart = record.indexOf(syntax.commentLineSeparator);
	auto const content		= commentStart ? record.substring(0, *commentStart) : record;
	if (content.trim().empty()) {
		return {RecordKind::Ignored, {}, rest};
	}

	auto const separator = content.indexOf(syntax.keyValueSeparator);
	if (!separator) {
		return {RecordKind::Malformed, {}, rest};
	}
	auto const key = content.substring(0, *separator).trim();
	if (key.empty()) {
		return {RecordKind::EmptyKey, {}, rest};
	}

	auto const value = content.substring(*separator + syntax.keyValueSeparator.size()).trim();
	return {RecordKind::Entry, {key, value}, rest};
}


using Slots = Solace::ArrayView<Entry>;

/// Stop at a matching key or the first vacant slot. Even a full table has a bounded miss.
Optional<Slots::size_type>
findSlot(Slots slots, StringView key) noexcept {
	if (slots.empty() || key.empty()) {
		return none;
	}
	auto i = static_cast<Slots::size_type>(key.hashCode() % slots.size());
	for (auto remaining = slots.size(); remaining > 0; --remaining) {
		if (slots[i].key.empty() || slots[i].key == key) {
			return Optional<Slots::size_type>{i};
		}
		if (++i == slots.size()) {
			i = 0;
		}
	}
	return none;
}

DetailedResult<Config>
parseChecked(Result<StringView> text, Syntax syntax) noexcept {
	if (!text) {
		return Diagnostic{text.moveError(), none};
	}
	return parseConfigDetailed(*text, syntax);
}


Error
cause(Diagnostic error) noexcept {
	return error.cause;
}

}  // anonymous namespace


Error
kvic::makeConfigError(ConfigError code, StringView tag) noexcept {
	return Error{ErrorCategory, std::to_underlying(code), tag};
}


Result<Syntax>
Syntax::copyTo(Solace::MutableMemoryView storage) const noexcept {
	auto const required =
		static_cast<std::size_t>(keyValueSeparator.size()) + recordsSeparator.size() + commentLineSeparator.size();
	if (storage.size() < required) {
		return makeConfigError(ConfigError::BufferTooSmall, "Syntax::copyTo");
	}

	auto	   dest = static_cast<char*>(storage.dataAddress());
	auto const copy = [&dest](StringView source) {
		if (source.empty()) {
			return StringView{};
		}
		auto const view = StringView{dest, source.size()};
		std::memcpy(dest, source.data(), source.size());
		dest += source.size();
		return view;
	};
	return Syntax{copy(keyValueSeparator), copy(recordsSeparator), copy(commentLineSeparator), validation};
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
	while (!_rest.empty()) {
		auto const record = nextRecord(_rest, _syntax);
		_rest			  = record.rest;
		if (record.kind == RecordKind::Entry) {
			_entry = record.entry;
			return *this;
		}
	}
	_atEnd = true;
	_entry = {};
	return *this;
}


Result<ConfigIndex>
Config::index(Slots slots) const noexcept {
	std::ranges::fill(slots, Entry{});
	for (auto const entry : *this) {
		auto const slot = findSlot(slots, entry.key);
		if (!slot) {
			return makeConfigError(ConfigError::IndexFull, "Config::index");
		}
		slots[*slot] = entry;
	}

	return ConfigIndex{slots};
}


Optional<StringView>
ConfigIndex::get(StringView key) const noexcept {
	auto const slot = findSlot(_slots, key);
	if (!slot || _slots[*slot].key.empty()) {
		return none;
	}
	return Optional<StringView>{_slots[*slot].value};
}


bool
Config::has(StringView key) const noexcept {
	return std::ranges::any_of(*this, [key](Entry entry) noexcept { return entry.key == key; });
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


DetailedResult<Config>
kvic::parseConfigDetailed(StringView text, Syntax syntax) noexcept {
	Solace::uint32 count = 0;
	Solace::uint32 index = 0;
	auto		   rest	 = text;
	while (!rest.empty()) {
		auto const offset  = static_cast<Solace::uint32>(text.size() - rest.size());
		auto const failure = [index, offset](ConfigError code) {
			return Diagnostic{makeConfigError(code, "parseConfig"), RecordPosition{index, offset}};
		};
		auto const record = nextRecord(rest, syntax);
		if (record.kind == RecordKind::Malformed) {
			return failure(ConfigError::MissingSeparator);
		}
		if (syntax.validation == Validation::Strict) {
			if (record.kind == RecordKind::EmptyKey) {
				return failure(ConfigError::EmptyKey);
			}
			// Only strict validation needs to recheck the prefix. It needs no scratch storage.
			if (record.kind == RecordKind::Entry && count != 0 &&
				Config{text.substring(0, offset), syntax, count}.has(record.entry.key)) {
				return failure(ConfigError::DuplicateKey);
			}
		}
		if (record.kind == RecordKind::Entry) {
			++count;
		}
		++index;
		rest = record.rest;
	}

	return Config{text, syntax, count};
}


Result<Config>
kvic::parseConfig(StringView text, Syntax syntax) noexcept {
	return parseConfigDetailed(text, syntax).mapError(cause);
}

DetailedResult<Config>
kvic::parseConfigDetailed(char const* text, Syntax syntax) noexcept {
	return parseChecked(Solace::makeStringView(text), syntax);
}


Result<Config>
kvic::parseConfig(char const* text, Syntax syntax) noexcept {
	return parseConfigDetailed(text, syntax).mapError(cause);
}

DetailedResult<Config>
kvic::parseConfigDetailed(Solace::MemoryView text, Syntax syntax) noexcept {
	return parseChecked(Solace::makeStringView(text), syntax);
}


Result<Config>
kvic::parseConfig(Solace::MemoryView text, Syntax syntax) noexcept {
	return parseConfigDetailed(text, syntax).mapError(cause);
}
