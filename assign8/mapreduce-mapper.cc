/**
 * File: mapreduce-mapper.cc
 * -------------------------
 * Presents the implementation of the MapReduceMapper class,
 * which is charged with the responsibility of pressing through
 * a supplied input file through the provided executable and then
 * splaying that output into a large number of intermediate files
 * such that all keys that hash to the same value appear in the same
 * intermediate.
 */

#include "mapreduce-mapper.h"
#include "mr-names.h"
#include "string-utils.h"
#include <vector>
#include <fstream>
#include <iomanip>
#include <sstream>
#include "ostreamlock.h"         // for oslock, osunlock
#include <iostream>
#include <string>
using namespace std;

MapReduceMapper::MapReduceMapper(const string& serverHost, unsigned short serverPort,
		const string& cwd, const string& executable,
		const string& outputPath, unsigned short numHashCodes) :
	MapReduceWorker(serverHost, serverPort, cwd, executable, outputPath) {
		this->numHashCodes = numHashCodes;
	}

void MapReduceMapper::map() const {
	while (true) {
		string name;
		if (!requestInput(name)) break;
		alertServerOfProgress("About to process \"" + name + "\".");
		string base = extractBase(name);
		string output = outputPath + "/" + changeExtension(base, "input", "mapped");
		bool success = processInput(name, output);
		if (!success) { remove(output.c_str()); notifyServer(name, false); continue; }
		// A retried job replaces its partitions; append would duplicate old rows.
		vector<ofstream> partitions(numHashCodes);
		for (size_t i = 0; i < numHashCodes; ++i) {
			string suffix = numberToString(i) + ".mapped";
			partitions[i].open(outputPath + "/" + changeExtension(base, "input", suffix));
			if (!partitions[i]) success = false;
		}

		string key;
		int value;
		ifstream inFile(output);
		while(inFile >> key >> value) {
			size_t hashValue = hash<string>()(key) % numHashCodes;
			partitions[hashValue] << key << " " << value << '\n';
		}
		inFile.close();
		for (ofstream& part: partitions) { part.flush(); if (!part) success = false; part.close(); }
		remove(output.c_str()); // remove the intermediate file
		notifyServer(name, success);
	}

	alertServerOfProgress("Server says no more input chunks, so shutting down.");
}
