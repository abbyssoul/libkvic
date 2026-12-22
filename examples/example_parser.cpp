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

#include <kvic/kvic.hpp>

#include <solace/stringView.hpp>
#include <solace/output_utils.hpp>

#include <iostream>
#include <fstream>
#include <iomanip>
#include <getopt.h>


using namespace Solace;
using namespace kvic;

const auto kDefaultConfigName = StringView{"config.cfg"};


/// Print application usage
int usage(const char* progname) {
	std::cout << "Usage: " << progname
			  << "[-f <filename>] "
			  << "[-h] "
			  << " [KEY]..."
			  << std::endl;

	std::cout << "Read config-file and print value of a given key\n\n"
			  << "Options: \n"
			  << " -f <FILENAME> - config file name [Default: " << kDefaultConfigName << "]\n"
			  << " -h - Display help and exit\n"
			  << std::endl;

	return EXIT_SUCCESS;
}


/**
 * A simple example of reading key-value separated config file using kvic library
 */
int main(int argc, char* const* argv) {
	StringView configName;

	int c;
	while ((c = getopt(argc, argv, "f:h")) != -1)
		switch (c) {
		case 'f': {
			configName = optarg;
		} break;
		case 'h':
			return usage(argv[0]);
		default:
			return EXIT_FAILURE;
	}

	if (!configName) {
		return usage(argv[0]);
	}

	auto result = parseConfigFile(configName);
	if (!result) {
		std::cerr << "Failed to parse config-file: " << std::quoted(configName.data())  << '\n'
				  << result.getError()
				  << std::endl;
		return EXIT_FAILURE;
	}

	auto const& config = *result;
	if (optind < argc) {
		for (int i = optind; i < argc; ++i) {
			auto key = StringView(argv[i]);
			if (auto maybeValue = config.get(key)) {
				std::cout << key << ": " <<  *maybeValue << std::endl;
			} else {
				std::cerr << configName << ": no key " << std::quoted(key.data()) <<  std::endl;
			}
		}
	} else {
		for (auto const& entry : config) {
			std::cout << entry.key << ": " << entry.value << std::endl;
		}
	}


	return EXIT_SUCCESS;
}
