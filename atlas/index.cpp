// Offline builder for the pinned Stack Overflow ZIM's uncompressed directory.
// Content is still read through Kiwix. Only the title index and answer redirects are used here.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
using namespace std;
template <class T> T readnum(const char *p) {
  T a;
  memcpy(&a, p, sizeof a);
  return a;
}
const char *datafile;
uint64_t dir;
unsigned first, last;
const char *entry(unsigned i) { return datafile + readnum<uint64_t>(datafile + dir + 8ULL * i); }
const char *key(const char *p) { return p + (readnum<uint16_t>(p) == 65535 ? 12 : 16); }
unsigned start(const char *value) {
  unsigned a = 1, b = readnum<uint32_t>(datafile + 24);
  while (a < b) {
    auto i = (a + b) / 2;
    auto p = entry(i);
    if (p[3] == 'C' && strcmp(key(p), value) < 0)
      a = i + 1;
    else
      b = i;
  }
  return a;
}
template <class F> void questions(F f) {
  auto p = entry(first);
  for (unsigned i = first; i < last; i += 2) {
    auto next = p + 12 + strlen(p + 12) + 2;
    if (readnum<unsigned>(p + 8) != i + 1 || readnum<uint16_t>(next) != 11) {
      cerr << "Unexpected entry " << i << endl;
      exit(2);
    }
    auto title = next + 16 + strlen(next + 16) + 1;
    unsigned id = 0;
    for (auto q = p + 22; *q; q++)
      id = id * 10 + (*q - '0');
    f((i - first) / 2, id, title);
    p = title + strlen(title) + 1;
  }
}
template <class F> void tokens(const char *title, F f) {
  char word[26];
  int n = 0;
  for (const unsigned char *p = (const unsigned char *)title;; p++) {
    int c = *p;
    if (c >= 'A' && c <= 'Z')
      c += 32;
    if ((c >= 'a' && c <= 'z') || (n && (c == '#' || c == '+' || (c >= '0' && c <= '9')))) {
      if (n < 25)
        word[n++] = c;
    } else {
      if (n && n < 25) {
        word[n] = 0;
        f(word);
      }
      n = 0;
      if (!c)
        break;
    }
  }
}
constexpr int N = 2400;
unordered_map<string, int> vocab;
template <class F> void terms(const char *title, F fn) {
  int ids[40], k = 0;
  tokens(title, [&](const char *word) {
    auto x = vocab.find(word);
    if (x != vocab.end() && k < 40 && find(ids, ids + k, x->second) == ids + k)
      ids[k++] = x->second;
  });
  fn(ids, k);
}
template <class T> void dump(const char *path, const vector<T> &v) {
  ofstream out(path, ios::binary);
  out.write((const char *)v.data(), v.size() * sizeof(T));
  if (!out)
    exit(3);
}
void learn() {
  unordered_map<string, int> counts;
  unordered_set<string> skip;
  ifstream filter("stop.txt");
  string s;
  while (filter >> s)
    skip.insert(s);
  questions([&](unsigned i, unsigned id, const char *title) {
    if (i % 20 == 0)
      tokens(title, [&](const char *word) { counts[word]++; });
  });
  vector<pair<int, string>> sorted;
  for (auto &w : counts)
    if (!skip.count(w.first))
      sorted.emplace_back(-w.second, w.first);
  sort(sorted.begin(), sorted.end());
  ofstream words("words.txt");
  for (int i = 0; i < N; i++) {
    auto w = sorted.at(i).second;
    vocab[w] = i;
    words << w << "\n";
  }
  cerr << "Vocabulary ready\n";
  vector<unsigned> pairs(N * N);
  questions([&](unsigned i, unsigned id, const char *title) {
    terms(title, [&](int *a, int n) {
      for (int j = 0; j < n; j++)
        for (int k = 0; k < n; k++)
          pairs[a[j] * N + a[k]]++;
    });
  });
  dump("counts.bin", pairs);
}
void project();
int main(int argc, char **argv) {
  if (argc != 3)
    return 1;
  int fd = open(argv[2], O_RDONLY);
  struct stat st;
  if (fd < 0 || fstat(fd, &st))
    return 1;
  datafile = (char *)mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  if (datafile == MAP_FAILED || readnum<uint32_t>(datafile) != 72173914 ||
      readnum<uint32_t>(datafile + 24) != 95899625)
    return 1;
  dir = readnum<uint64_t>(datafile + 32);
  first = start("questions/0");
  last = start("questions/:");
  cerr << first << " " << last << endl;
  if (string(argv[1]) == "learn")
    learn();
  else
    project();
}

#include <cmath>
struct Point {
  uint32_t id;
  uint16_t x, y, term, answers;
};
struct Term {
  string name;
  double x, y;
  int group, freq;
  double weight;
};
static uint32_t split(uint32_t x) {
  x = (x | (x << 8)) & 0x00ff00ff;
  x = (x | (x << 4)) & 0x0f0f0f0f;
  x = (x | (x << 2)) & 0x33333333;
  return (x | (x << 1)) & 0x55555555;
}
void project() {
  ifstream in("layout.tsv");
  Term termsById[N + 1];
  for (int i = 0; i < N; i++) {
    auto &t = termsById[i];
    if (!(in >> t.name >> t.x >> t.y >> t.group >> t.freq >> t.weight))
      exit(4);
    vocab[t.name] = i;
  }
  termsById[N] = {"Other", 4500, 61500, 14, 0, 0};
  vector<uint16_t> answers((last - first) / 2);
  auto p = entry(start("a/"));
  auto end = entry(start("b"));
  unsigned redirects = 0;
  while (p < end) {
    auto to = readnum<unsigned>(p + 8);
    if (to >= first && to < last) {
      answers[(to - first) / 2]++;
      redirects++;
    }
    p = key(p);
    p += strlen(p) + 1;
    p += strlen(p) + 1;
  }
  cerr << redirects << " answer redirects\n";
  struct Row {
    uint32_t order, offset;
    Point pt;
  };
  vector<Row> rows;
  rows.reserve(answers.size());
  unsigned maxId = 0, offset = 0;
  ofstream titles("titles.dat", ios::binary);
  vector<unsigned> assignment(N + 1);
  questions([&](unsigned i, unsigned id, const char *title) {
    int label = N;
    double best = 0;
    double x = 0, y = 0;
    terms(title, [&](int *a, int n) {
      // Prefer specific terms with corroborating terms nearby. Do not put a
      // Python/SQL question in an unrelated region halfway across the map.
      for (int j = 0; j < n; j++) {
        auto &t = termsById[a[j]];
        double score = t.weight;
        for (int k = 0; k < n; k++)
          if (j != k) {
            auto &u = termsById[a[k]];
            double dx = (t.x - u.x) / 6000, dy = (t.y - u.y) / 6000;
            score += 0.60 * u.weight / (1 + dx * dx + dy * dy);
          }
        if (score > best) {
          best = score;
          label = a[j];
        }
      }
      auto &t = termsById[label];
      double w = t.weight + 0.12;
      x = w * t.x;
      y = w * t.y;
      for (int j = 0; j < n; j++)
        if (a[j] != label) {
          auto &u = termsById[a[j]];
          double dx = (t.x - u.x) / 4500, dy = (t.y - u.y) / 4500;
          double v = (u.weight + 0.025) / (1 + dx * dx + dy * dy);
          x += u.x * v;
          y += u.y * v;
          w += v;
        }
      x /= w;
      y /= w;
    });
    // Deterministic bounded jitter separates duplicate titles and single-term posts.
    uint32_t seed = id;
    auto noise = [&]() {
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      return seed / 4294967296. - 0.5;
    };
    auto &t = termsById[label];
    double size = label == N ? 1850 : 350 + min(1050., sqrt((double)t.freq) * 1.28);
    auto coord = [&](double z) {
      double a = 0;
      for (int j = 0; j < 6; j++)
        a += noise();
      return uint16_t(clamp(z + a * size, 1., 65534.));
    };
    Point pt{id, coord(x), coord(y), (uint16_t)label, answers[i]};
    assignment[label]++;
    rows.push_back({split(pt.x) | (split(pt.y) << 1), offset, pt});
    maxId = max(maxId, id);
    auto bytes = strlen(title) + 1;
    titles.write(title, bytes);
    offset += bytes;
  });
  titles.close();
  cerr << rows.size() << " topics, " << assignment[N] << " unclassified, max id " << maxId
       << ", title bytes " << offset << endl;
  sort(rows.begin(), rows.end(), [](auto &a, auto &b) { return a.order < b.order; });
  vector<uint32_t> lookup(maxId + 1);
  ofstream points("points.dat", ios::binary);
  for (unsigned i = 0; i < rows.size(); i++) {
    lookup[rows[i].pt.id] = i + 1;
    points.write((char *)&rows[i], sizeof(Row));
  }
  points.close();
  dump("lookup.dat", lookup);
  ofstream out("terms.tsv");
  out << rows.size() << "\t" << redirects << "\n";
  for (unsigned i = 0; i <= N; i++) {
    auto &t = termsById[i];
    out << t.name << "\t" << (int)t.x << "\t" << (int)t.y << "\t" << t.group << "\t" << t.freq
        << "\t" << assignment[i] << "\n";
  }
}
