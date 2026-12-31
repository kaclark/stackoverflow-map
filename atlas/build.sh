#!/bin/sh
set -eu
cd /atlas
if [ "$(stat -c%s points.dat 2>/dev/null || true)" = 483050800 ] &&
   [ "$(stat -c%s titles.dat 2>/dev/null || true)" = 1356750477 ] &&
   [ "$(stat -c%s lookup.dat 2>/dev/null || true)" = 319672268 ] &&
   [ -s terms.tsv ]; then
    echo "July 2026 atlas already indexed."
    exit 0
fi
# Work in the same volume, publishing the catalog only after validation.
mkdir -p pending
cd pending
cp /opt/atlas/stop.txt .
index-zim learn /data/archive.zim
python /opt/atlas/embed.py
index-zim project /data/archive.zim
python /opt/atlas/verify.py .
mv points.dat titles.dat lookup.dat terms.tsv ../
