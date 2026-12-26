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
#pragma once
#ifndef KVIC_KVIC_HPP
#define KVIC_KVIC_HPP

#include <textparse/parse.hpp>

#include <solace/arrayView.hpp>
#include <solace/atom.hpp>
#include <solace/error.hpp>
#include <solace/memoryResource.hpp>
#include <solace/mutableMemoryView.hpp>
#include <solace/optional.hpp>
#include <solace/result.hpp>
#include <solace/stringView.hpp>
#include <solace/utils.hpp>  // mv

#include <cstddef>  // ptrdiff_t
#include <iterator>	 // input_iterator_tag


/**
 * kvic reads key-value configs without allocating.
 *
 * A config is a sequence of records, one `key: value` pair each, in the spirit of RFC 822 headers:
 * @code
 * ; A comment runs to the end of its record.
 * name: kvic
 * threads: 4  ; and may follow a value
 * @endcode
 *
 * Parsing validates a text and returns a `Config`: a view of that text. Keys and values are views into it too,
 * so the text must outlive the config. Nothing is copied: a caller who needs a value to outlive the text makes
 * an owned copy of it explicitly. Lookups scan the text, so they cost time proportional to its size and no memory.
 *
 * A config file is mapped into memory (see `parseConfigFile`); a stream, such as a pipe, is read into a buffer
 * the caller provides (see `readConfig`).
 */
namespace kvic {


/// Alias for the error type used throughout the library
using Error = Solace::Error;

/// Alias for the result type used throughout the library
template<typename T>
using Result = Solace::Result<T, Error>;


/// Zero-based physical record number (including blank records) and byte offset of its start.
struct RecordPosition {
	Solace::uint32 recordIndex;
	Solace::uint32 byteOffset;
};

/// I/O failures have no record position.
struct Diagnostic {
	Error							 cause;
	Solace::Optional<RecordPosition> position;
};

template <typename T>
using DetailedResult = Solace::Result<T, Diagnostic>;

/// Category of the errors that kvic reports.
inline constexpr Solace::AtomValue ErrorCategory = Solace::atom("kvic");

/// Why a config could not be parsed or a value not found.
enum class ConfigError : int {
	MissingSeparator = 1,  ///< A record has no key-value separator.
	NoSuchKey,			   ///< The config has no record for the key.
	BufferTooSmall,		   ///< A stream does not fit into the buffer provided to read it.
	EmptyKey,			   ///< A strict config contains an empty key.
	DuplicateKey,		   ///< A strict config repeats a key.
	IndexFull,			   ///< More distinct keys than index slots.
};

/// Make an error of the kvic category.
[[nodiscard]]
Error makeConfigError(ConfigError code, Solace::StringView tag) noexcept;


inline constexpr Solace::StringLiteral DefaultKeyValueSeparator{":"};
inline constexpr Solace::StringLiteral DefaultRecordSeparator{"\n"};
inline constexpr Solace::StringLiteral DefaultCommentSeparator{";"};


enum class Validation {
	Permissive,	 ///< Skip empty keys and use the last value of each key.
	Strict,		 ///< Reject empty and duplicate keys.
};

/// Separator bytes are borrowed and must stay unchanged. An empty comment separator disables comments.
struct Syntax {
	Solace::StringView keyValueSeparator{DefaultKeyValueSeparator};
	Solace::StringView recordsSeparator{DefaultRecordSeparator};
	Solace::StringView commentLineSeparator{DefaultCommentSeparator};
	Validation		   validation{Validation::Permissive};

	/// Copy transient separators into disjoint caller storage. Keep that storage alive like the config text.
	[[nodiscard]] Result<Syntax> copyTo(Solace::MutableMemoryView storage) const noexcept;
};


/// One record of a config. Both views point into the config text; surrounding whitespace is trimmed.
struct Entry {
	Solace::StringView key;
	Solace::StringView value;
};


/// A lookup table borrowing both the config text and caller-owned slots.
class ConfigIndex {
public:
	[[nodiscard]] bool has(Solace::StringView key) const noexcept { return get(key).isSome(); }

	[[nodiscard]] Solace::Optional<Solace::StringView> get(Solace::StringView key) const noexcept;

	template <textparse::Parsable T>
	[[nodiscard]]
	Result<T> getAs(Solace::StringView key) const noexcept {
		auto const value = get(key);
		if (!value) {
			return makeConfigError(ConfigError::NoSuchKey, key);
		}

		return textparse::parse<T>(*value);
	}

private:
	friend class Config;
	explicit ConfigIndex(Solace::ArrayView<Entry> slots) noexcept
		: _slots{slots} {}

	Solace::ArrayView<Entry> _slots;
};


/**
 * A validated config: a view of its text. It is trivially copyable and owns nothing.
 * Records with an empty key are skipped. When a key repeats, the last record wins.
 */
class Config {
public:
	/// Forward iterator (returning independent Entry values in record order).
	class Iterator {
	public:
		using iterator_concept	= std::forward_iterator_tag;
		using iterator_category = std::input_iterator_tag;
		using value_type		= Entry;
		using difference_type	= std::ptrdiff_t;
		using reference			= Entry;

		struct ArrowProxy {
			Entry		 entry;
			Entry const* operator->() const noexcept { return &entry; }
		};
		using pointer = ArrowProxy;

		constexpr Iterator() noexcept = default;
		Iterator(Solace::StringView text, Syntax syntax) noexcept;

		reference operator* () const noexcept { return _entry; }
		pointer	  operator->() const noexcept { return ArrowProxy{_entry}; }

		Iterator& operator++ () noexcept;
		Iterator operator++ (int) noexcept {  // NOLINT(readability/casting): postfix increment
			auto const self = *this;
			++(*this);
			return self;
		}

		bool operator== (Iterator const& rhs) const noexcept {
			return _atEnd == rhs._atEnd && (_atEnd || _entry.key.data() == rhs._entry.key.data());
		}

	private:
		Solace::StringView _rest;
		Syntax _syntax;
		Entry _entry;
		bool _atEnd{true};
	};

	constexpr Config() noexcept = default;

	/// Text of the config.
	constexpr Solace::StringView text() const noexcept { return _text; }

	/// Syntax the config was parsed with.
	constexpr Syntax syntax() const noexcept { return _syntax; }

	Iterator begin() const noexcept { return Iterator{_text, _syntax}; }
	Iterator end() const noexcept { return Iterator{}; }

	/// Number of records, the repeated keys included.
	[[nodiscard]]
	constexpr Solace::uint32 size() const noexcept {
		return _size;
	}

	/// Build a last-wins lookup table. Slots are scratch space until success and must then remain unchanged.
	[[nodiscard]] Result<ConfigIndex> index(Solace::ArrayView<Entry> slots) const noexcept;

	[[nodiscard]]
	constexpr bool empty() const noexcept {
		return _size == 0;
	}

	[[nodiscard]]
	bool has(Solace::StringView key) const noexcept;

	/// Value of the last record with the given key.
	[[nodiscard]]
	Solace::Optional<Solace::StringView> get(Solace::StringView key) const noexcept;

	/**
	 * Value of the last record with the given key, converted to T with textparse::parse<T>.
	 * @return The value, ConfigError::NoSuchKey if there is no such key, or the textparse error.
	 */
	template <textparse::Parsable T>
	[[nodiscard]]
	Result<T> getAs(Solace::StringView key) const noexcept {
		auto const value = get(key);
		if (!value) {
			return makeConfigError(ConfigError::NoSuchKey, key);
		}

		return textparse::parse<T>(*value);
	}

private:
	friend DetailedResult<Config> parseConfigDetailed(Solace::StringView text, Syntax syntax) noexcept;

	constexpr Config(Solace::StringView text, Syntax syntax, Solace::uint32 size) noexcept
		: _text{text}
		, _syntax{syntax}
		, _size{size} {}

	Solace::StringView _text;
	Syntax _syntax;
	Solace::uint32	   _size{0};
};


/// Validate immutable text and report the failing physical record and byte offset.
[[nodiscard]] DetailedResult<Config> parseConfigDetailed(Solace::StringView text, Syntax syntax = {}) noexcept;

/// Check the native input length before constructing a StringView.
[[nodiscard]] DetailedResult<Config> parseConfigDetailed(char const* text, Syntax syntax = {}) noexcept;
[[nodiscard]] DetailedResult<Config> parseConfigDetailed(Solace::MemoryView text, Syntax syntax = {}) noexcept;

/// Compact form returning only the cause on failure.
[[nodiscard]] Result<Config> parseConfig(Solace::StringView text, Syntax syntax = {}) noexcept;


[[nodiscard]] Result<Config> parseConfig(char const* text, Syntax syntax = {}) noexcept;
[[nodiscard]] Result<Config> parseConfig(Solace::MemoryView text, Syntax syntax = {}) noexcept;

#if defined(_WIN32) || defined(KVIC_NO_POSIX)
#define KVIC_HAS_POSIX 0
#else
#define KVIC_HAS_POSIX 1

/**
 * A config mapped from a file. It owns the mapping that its config views. Move-only.
 */
class ConfigFile {
public:
	ConfigFile(Solace::MemoryResource&& mapping, Config config) noexcept
		: _mapping{Solace::mv(mapping)}
		, _config{config}
	{}

	ConfigFile(ConfigFile&& other) noexcept
		: _mapping{Solace::mv(other._mapping)}
		, _config{Solace::exchange(other._config, Config{})} {}

	ConfigFile& operator= (ConfigFile&& other) noexcept {
		if (this != &other) {
			// MemoryResource assignment swaps. Move through a temporary to release our old mapping here.
			_mapping = Solace::MemoryResource{Solace::mv(other._mapping)};
			_config	 = Solace::exchange(other._config, Config{});
		}
		return *this;
	}

	/// The config. It views this file's mapping, so it must not outlive this object.
	Config const& config() const& noexcept { return _config; }
	Config const& config() const&& = delete;

	Config::Iterator begin() const noexcept { return _config.begin(); }
	Config::Iterator end() const noexcept { return _config.end(); }

	[[nodiscard]]
	constexpr Solace::uint32 size() const noexcept { return _config.size(); }

	[[nodiscard]]
	constexpr bool empty() const noexcept { return _config.empty(); }

	[[nodiscard]]
	Result<ConfigIndex> index(Solace::ArrayView<Entry> slots) const noexcept { return _config.index(slots); }

	[[nodiscard]]
	bool has(Solace::StringView key) const noexcept { return _config.has(key); }

	[[nodiscard]]
	Solace::Optional<Solace::StringView> get(Solace::StringView key) const noexcept { return _config.get(key); }

	template <textparse::Parsable T>
	[[nodiscard]]
	Result<T> getAs(Solace::StringView key) const noexcept { return _config.getAs<T>(key); }

private:
	Solace::MemoryResource	_mapping;
	Config					_config;
};


/// Preserve parser diagnostics when mapping a file or reading a stream.
[[nodiscard]] DetailedResult<ConfigFile> parseConfigFileDetailed(Solace::StringView fileName,
																 Syntax				syntax = {}) noexcept;
[[nodiscard]] DetailedResult<ConfigFile> parseConfigFileDetailed(int fd, Syntax syntax = {}) noexcept;
[[nodiscard]] DetailedResult<Config>	 readConfigDetailed(int fd, Solace::MutableMemoryView buffer,
															Syntax syntax = {}) noexcept;

/// Map an immutable regular file. The nonempty name must not contain NUL. Replace files by rename.
[[nodiscard]]
Result<ConfigFile> parseConfigFile(Solace::StringView fileName, Syntax syntax = Syntax{}) noexcept;

/// Check a NUL-terminated path before constructing a StringView.
[[nodiscard]] DetailedResult<ConfigFile> parseConfigFileDetailed(char const* fileName, Syntax syntax = {}) noexcept;
[[nodiscard]] Result<ConfigFile>		 parseConfigFile(char const* fileName, Syntax syntax = {}) noexcept;

/// Map an open regular file into memory and parse it. The descriptor may be closed afterwards.
[[nodiscard]]
Result<ConfigFile> parseConfigFile(int fd, Syntax syntax = Syntax{}) noexcept;


/**
 * Read a stream, such as a pipe, to its end into a caller-provided buffer, and parse what was read.
 * Keep the buffer unchanged and alive. Overflow consumes one probe byte beyond the usable capacity
 * (the smaller of the buffer size and 65,535). An exact fit requires EOF.
 * @return The config, ConfigError::BufferTooSmall if the stream does not fit into the buffer, or a read error.
 */
[[nodiscard]]
Result<Config> readConfig(int fd, Solace::MutableMemoryView buffer, Syntax syntax = Syntax{}) noexcept;

#endif  // KVIC_HAS_POSIX

}  // End of namespace kvic
#endif  // KVIC_KVIC_HPP
