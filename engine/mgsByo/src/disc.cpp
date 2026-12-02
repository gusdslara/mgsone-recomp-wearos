#include <mgsbyo/disc.h>

#include <algorithm>
#include <fmt/format.h>
#include <fstream>
#include <set>
#include <utility>

namespace mgsbyo {
namespace {

void require(bool ok, const std::string &message) {
  if (!ok)
    throw FormatError(message);
}

std::span<const uint8_t> span(std::span<const uint8_t> data, int64_t offset,
                              int64_t size) {
  require(0 <= offset && offset <= int64_t(data.size()) && 0 <= size &&
              size <= int64_t(data.size()) - offset,
          fmt::format("range {:#x}+{:#x} exceeds {:#x}", offset, size,
                      data.size()));
  return data.subspan(size_t(offset), size_t(size));
}

uint32_t u32(std::span<const uint8_t> data, int64_t offset) {
  const auto p = span(data, offset, 4);
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 |
         uint32_t(p[3]) << 24;
}

uint16_t u16(std::span<const uint8_t> data, int64_t offset) {
  const auto p = span(data, offset, 2);
  return uint16_t(p[0] | p[1] << 8);
}

constexpr int64_t align(int64_t value) { return (value + 2047) & ~int64_t(2047); }

} // namespace

Bytes Disc::read(int64_t lba, int64_t size) const {
  require(lba >= 0 && size >= 0, "negative disc extent");
  std::ifstream stream(path_, std::ios::binary);
  require(bool(stream), "cannot open disc image " + path_.string());
  stream.seekg(lba * 2352);
  Bytes result;
  const int64_t sectors = (size + 2047) / 2048;
  result.reserve(size_t(sectors * 2048));
  uint8_t sector[2352];
  static constexpr uint8_t sync[12] = {0,    0xff, 0xff, 0xff, 0xff, 0xff,
                                       0xff, 0xff, 0xff, 0xff, 0xff, 0};
  for (int64_t i = 0; i < sectors; ++i) {
    stream.read(reinterpret_cast<char *>(sector), sizeof(sector));
    require(stream.gcount() == 2352 && std::equal(sync, sync + 12, sector),
            "bad raw sector");
    require(sector[15] == 2 && !(sector[18] & 0x20),
            "expected MODE2/Form1 sector");
    result.insert(result.end(), sector + 24, sector + 2072);
  }
  result.resize(size_t(size));
  return result;
}

std::map<std::string, DiscFile> Disc::files() const {
  const Bytes pvd = read(16, 2048);
  static constexpr uint8_t magic[7] = {1, 'C', 'D', '0', '0', '1', 1};
  require(std::equal(magic, magic + 7, pvd.begin()),
          "missing ISO9660 primary descriptor");
  std::map<std::string, DiscFile> found;
  std::set<std::pair<uint32_t, uint32_t>> visited;

  const auto directory = [&](auto &self, uint32_t lba, uint32_t size,
                             const std::string &prefix) -> void {
    require(visited.emplace(lba, size).second, "directory cycle");
    const Bytes data = read(lba, size);
    int64_t offset = 0;
    while (offset < int64_t(data.size())) {
      const uint8_t length = data[size_t(offset)];
      if (!length) {
        offset = align(offset + 1);
        continue;
      }
      const auto row = span(data, offset, length);
      require(length >= 34, "short directory record");
      const auto rawName = span(row, 33, row[32]);
      const bool special =
          rawName.size() == 1 && (rawName[0] == 0 || rawName[0] == 1);
      if (!special) {
        std::string name;
        for (const uint8_t c : rawName) {
          require(c < 0x80, "non-ASCII ISO name");
          name += char(c);
        }
        name = name.substr(0, name.find(';'));
        require(name.find('/') == std::string::npos && name != "." &&
                    name != "..",
                "unsafe ISO name");
        const std::string path = prefix + "/" + name;
        const uint32_t extent = u32(row, 2);
        const uint32_t count = u32(row, 10);
        if (row[25] & 2) {
          self(self, extent, count, path);
        } else {
          require(!found.contains(path), "duplicate ISO file");
          found[path] = {extent, count};
        }
      }
      offset += length;
    }
  };
  directory(directory, u32(pvd, 158), u32(pvd, 166), "");
  return found;
}

std::vector<Stage> stages(std::span<const uint8_t> data) {
  const uint32_t tableSize = u32(data, 0);
  require(tableSize % 12 == 0 && tableSize > 0, "invalid stage table size");
  span(data, 4, tableSize);
  std::vector<Stage> entries;
  std::set<std::string> names;
  for (int64_t offset = 4; offset < 4 + int64_t(tableSize); offset += 12) {
    const auto raw = span(data, offset, 8);
    std::string name;
    for (const uint8_t c : raw) {
      if (!c)
        break;
      require(c < 0x80, "unsafe stage name");
      name += char(c);
    }
    require(!name.empty() &&
                std::all_of(name.begin(), name.end(),
                            [](char c) {
                              return (c >= 'A' && c <= 'Z') ||
                                     (c >= 'a' && c <= 'z') ||
                                     (c >= '0' && c <= '9') || c == '_';
                            }),
            "unsafe stage name");
    entries.push_back({name, size_t(u32(data, offset + 8)) * 2048, {}});
    names.insert(name);
  }
  require(names.size() == entries.size(), "duplicate stage name");
  for (size_t i = 0; i < entries.size(); ++i) {
    const int64_t start = int64_t(entries[i].offset);
    const int64_t end = i + 1 < entries.size() ? int64_t(entries[i + 1].offset)
                                               : int64_t(data.size());
    require(start >= align(4 + tableSize) && end > start,
            "unordered stage extents");
    entries[i].data = span(data, start, end - start);
  }
  return entries;
}

std::vector<StageMember> stageMembers(std::span<const uint8_t> data) {
  const auto header = span(data, 0, 4);
  require(header[0] == 1 && header[1] == 0,
          "unsupported stage config version/padding");
  int64_t cursor = 2048;
  span(data, 0, cursor);
  struct Tag {
    uint16_t identity;
    uint8_t mode, ext;
    uint32_t value;
  };
  std::vector<Tag> tags;
  bool terminated = false;
  for (int64_t pos = 4; pos < cursor - 7; pos += 8) {
    const Tag tag{u16(data, pos), data[size_t(pos + 2)], data[size_t(pos + 3)],
                  u32(data, pos + 4)};
    if (tag.mode == 0) {
      terminated = true;
      break;
    }
    require(tag.mode == 'n' || tag.mode == 'c' || tag.mode == 'r' ||
                tag.mode == 's',
            fmt::format("unknown stage mode {:#x}", tag.mode));
    tags.push_back(tag);
  }
  if (!terminated)
    throw FormatError("unterminated stage config");
  std::vector<StageMember> members;
  bool cacheOpen = false;
  int64_t cacheStart = 0;
  for (size_t i = 0; i < tags.size(); ++i) {
    const Tag &tag = tags[i];
    int64_t start, size;
    if (tag.mode == 'c') {
      if (!cacheOpen) {
        require(tag.value == 0, "cache group must start at offset zero");
        cacheOpen = true;
        cacheStart = cursor;
      }
      if (tag.ext == 255) {
        require(int64_t(tag.value) >= cursor - cacheStart, "backwards cache end");
        span(data, cacheStart, tag.value);
        cursor = align(cacheStart + tag.value);
        cacheOpen = false;
        continue;
      }
      require(i + 1 < tags.size() && tags[i + 1].mode == tag.mode,
              "unterminated cached member");
      require(int64_t(tag.value) == cursor - cacheStart,
              "noncontiguous cache member");
      size = int64_t(tags[i + 1].value) - int64_t(tag.value);
      start = cacheStart + tag.value;
      cursor = start + size;
    } else {
      require(!cacheOpen, "cache group missing end marker");
      start = cursor;
      size = tag.value;
      cursor = align(cursor + tag.value);
    }
    members.push_back({i, tag.identity, char(tag.ext), char(tag.mode),
                       size_t(start), span(data, start, size)});
  }
  require(!cacheOpen, "open cached section");
  require(cursor <= int64_t(data.size()), "stage payload exceeds extent");
  return members;
}

std::span<const uint8_t> stageOverlay(std::span<const uint8_t> archive,
                                      const std::string &name) {
  for (const Stage &stage : stages(archive))
    if (stage.name == name)
      for (const StageMember &member : stageMembers(stage.data))
        if (member.extension == 'b')
          return member.payload;
  throw FormatError("stage " + name + " has no code overlay");
}

Bytes readFile(const std::filesystem::path &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    throw std::runtime_error("cannot read " + path.string());
  return Bytes(std::istreambuf_iterator<char>(in), {});
}

void writeFile(const std::filesystem::path &path, std::span<const uint8_t> data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char *>(data.data()),
            std::streamsize(data.size()));
  if (!out)
    throw std::runtime_error("cannot write " + path.string());
}

void writeFile(const std::filesystem::path &path, const std::string &text) {
  writeFile(path, std::span<const uint8_t>(
                      reinterpret_cast<const uint8_t *>(text.data()), text.size()));
}

} // namespace mgsbyo
