#pragma once

// The memory map (2.3): a project's notes and files grouped into topics,
// with the links between them, laid out for drawing.
//
// With meaning search (2.2), documents are grouped by meaning: each note or
// file's vector is the mean of its passages' vectors, and spherical k-means
// makes the topics; a topic is named by the words that set it apart (from
// its passages and file names). Without vectors, documents are grouped by
// their first folder. Links join each document to its closest neighbours in
// meaning, and topics that share such links. Remembered facts sit in the
// topic closest in meaning.
//
// Coordinates are abstract units (topics' circles don't overlap); the view
// scales them.

#include <cstdint>
#include <string>
#include <vector>

#include "locobrain_core/store.h"

namespace locobrain_core {

struct MapTopic {
  std::string label;               // "Delivery & Sync"
  std::vector<std::string> terms;  // up to 6, most telling first
  double x = 0, y = 0, r = 0;
  int docs = 0;
  int passages = 0;
};

struct MapDoc {
  std::string id;                  // the note or file source id
  std::string kind;                // note | file
  std::string label;               // file name / note title
  std::string path;                // file path in its folder / note title
  std::string root_title;          // folder name / note title
  std::string root_id;             // the imported folder's id ("" for a note)
  int topic = 0;
  int passages = 0;
  double x = 0, y = 0, r = 0;
};

struct MapLink {
  int a = 0, b = 0;                // doc indexes, or topic indexes when `topics` is true
  double weight = 0;               // 0..1
  bool topics = false;
};

struct MapFact {
  std::string id;
  std::string text;
  int topic = 0;
  double x = 0, y = 0;
};

struct MemoryMap {
  std::string mode;                // "meaning" | "folders" | "empty"
  std::vector<MapTopic> topics;
  std::vector<MapDoc> docs;
  std::vector<MapLink> links;
  std::vector<MapFact> facts;
  int hidden_docs = 0;             // beyond max_docs (the smallest are left out)
  double width = 0, height = 0;
};

// Builds the map of a project. `embed_model` is the meaning-search model
// ("" = group by folder). Deterministic: the same memory gives the same map.
MemoryMap build_memory_map(Store& store, const std::string& project_id, const std::string& embed_model,
                           size_t max_docs = 600);

}  // namespace locobrain_core
