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

#include <solace/memoryManager.hpp>
#include <solace/posixErrorDomain.hpp>
#include <solace/utils.hpp>  // mv

#include <algorithm>  // std::min
#include <cerrno>
#include <climits>  // PATH_MAX
#include <cstring>  // memcpy
#include <limits>

#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>


using namespace Solace;
using namespace kvic;


namespace /* anonymous */ {

/// The parser works on a StringView, so a config can not be larger than the largest StringView.
constexpr size_t MaxConfigSize = std::numeric_limits<StringView::size_type>::max();


/// Unmaps a memory-mapped file when the config file that owns the mapping is destroyed.
struct MappedFileDisposer final : public MemoryResource::Disposer {
	void dispose(MemoryView* view) const override {
		auto const size = view->size();
		auto addr = const_cast<MemoryView::MutableMemoryAddress>(view->dataAddress());
		if (addr && size > 0) {
			// Called from a destructor: an unmap failure leaves nothing for the caller to do.
			munmap(addr, size);
		}
	}
};

MappedFileDisposer MappedFileDisposerInstance{};


/// Close a file descriptor when leaving the scope.
struct FileDescriptorGuard {
	~FileDescriptorGuard() { close(fd); }
	int fd;
};


kvic::Result<ConfigFile>
parseMapping(MemoryResource&& mapping, Syntax syntax) noexcept {
	auto const content = mapping.view();
	auto maybeConfig = parseConfig(StringView{content}, syntax);
	if (!maybeConfig) {
		return maybeConfig.moveError();
	}

	// Keys and values borrow from the mapping, which the config file takes over.
	return Ok(ConfigFile{mv(mapping), *maybeConfig});
}

}  // anonymous namespace


auto kvic::parseConfigFile(StringView configFileName, Syntax syntax) noexcept -> Result<ConfigFile> {
	// A StringView is not NUL-terminated: copy the name for open().
	char fileName[PATH_MAX];
	if (configFileName.size() >= sizeof(fileName)) {
		return Error{SystemCategory, ENAMETOOLONG, "parseConfigFile"};
	}
	memcpy(fileName, configFileName.data(), configFileName.size());
	fileName[configFileName.size()] = 0;

	auto const fd = open(fileName, O_RDONLY | O_CLOEXEC);
	if (fd == -1) {
		return makeErrno("open");
	}

	// A mapping stays valid after its file descriptor is closed.
	auto const guard = FileDescriptorGuard{fd};

	return parseConfigFile(guard.fd, syntax);
}


auto kvic::parseConfigFile(int fd, Syntax syntax) noexcept -> Result<ConfigFile> {
	struct stat fileStats;
	if (fstat(fd, &fileStats) != 0) {
		return makeErrno("fstat");
	}

	if (S_ISDIR(fileStats.st_mode)) {
		return makeError(GenericError::ISDIR, "parseConfigFile");
	}

	// Only a regular file can be mapped. Read other files, such as pipes, with readConfig().
	if (!S_ISREG(fileStats.st_mode)) {
		return makeError(GenericError::SPIPE, "parseConfigFile");
	}

	auto const fileSize = static_cast<size_t>(fileStats.st_size);
	if (fileSize > MaxConfigSize) {
		return makeError(GenericError::FBIG, "parseConfigFile");
	}

	if (fileSize == 0) {
		return parseMapping(MemoryResource{}, syntax);
	}

	auto addr = mmap(nullptr, fileSize, PROT_READ, MAP_PRIVATE, fd, 0);
	if (addr == MAP_FAILED) {
		return makeErrno("mmap");
	}

	return parseMapping(MemoryResource{wrapMemory(addr, fileSize), &MappedFileDisposerInstance}, syntax);
}


auto kvic::readConfig(int fd, MutableMemoryView buffer, Syntax syntax) noexcept -> Result<Config> {
	auto const capacity = std::min<size_t>(buffer.size(), MaxConfigSize);
	size_t bytesRead = 0;
	while (true) {
		if (bytesRead == capacity) {
			// The buffer is full: the stream fits only if it ends here.
			char probe;
			auto const nbProbed = read(fd, &probe, 1);
			if (nbProbed < 0 && errno == EINTR) {
				continue;
			}
			if (nbProbed < 0) {
				return makeErrno("read");
			}
			if (nbProbed > 0) {
				return makeConfigError(ConfigError::BufferTooSmall, "readConfig");
			}
			break;
		}

		auto dest = buffer.slice(bytesRead, capacity);
		auto const nbRead = read(fd, dest.dataAddress(), dest.size());
		if (nbRead < 0) {
			if (errno == EINTR) {
				continue;
			}

			return makeErrno("read");
		}

		if (nbRead == 0) {
			break;
		}

		bytesRead += static_cast<size_t>(nbRead);
	}

	auto const text = StringView{reinterpret_cast<char const*>(buffer.dataAddress()),
								 static_cast<StringView::size_type>(bytesRead)};

	return parseConfig(text, syntax);
}
