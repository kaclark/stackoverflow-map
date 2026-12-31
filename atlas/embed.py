"""A landmark map from document co-occurrence. Run in the index directory."""

from pathlib import Path

import numpy as np
from sklearn.cluster import KMeans
from sklearn.decomposition import TruncatedSVD
from sklearn.manifold import TSNE
from sklearn.metrics.pairwise import euclidean_distances
from sklearn.preprocessing import normalize

words = Path("words.txt").read_text().splitlines()
n = len(words)
count = np.fromfile("counts.bin", dtype="<u4").reshape(n, n).astype(float)
freq = count.diagonal().copy()
np.fill_diagonal(count, 0)
# Positive pointwise mutual information, shrinking evidence from small counts.
lift = (count * 24152540) / (freq[:, None] * freq[None, :])
features = np.log2(lift.clip(min=1)) * count / (count + 30)
latent = normalize(TruncatedSVD(96, n_iter=8, random_state=17).fit_transform(normalize(features)))
xy = TSNE(
    n_components=2, perplexity=32, learning_rate="auto", max_iter=1200, init="pca", random_state=11
).fit_transform(latent)
groups = KMeans(n_clusters=14, n_init=20, random_state=12).fit_predict(xy)
dist = euclidean_distances(xy)
neighbors = dist.argsort()[:, 1:11]
near = np.take_along_axis(lift, neighbors, axis=1)
rng = np.random.default_rng(11)
random = np.take_along_axis(lift, rng.integers(0, n, (n, 10)), axis=1)
print("Median title co-occurrence lift. Nearest 10:", np.median(near), "random:", np.median(random))
# Scale both axes to 16-bit coordinates with room for contextual offsets.
xy = (xy - xy.min(0)) / np.ptp(xy, axis=0) * 0.87 + 0.065
# A title's most informative word gets the most say, using context specificity.
p = count / count.sum(axis=1, keepdims=True)
info = (p * np.log2(lift.clip(min=1e-6))).sum(axis=1)
weight = np.clip(info, 0.04, 3.2)
for g in range(max(groups) + 1):
    print(g, " ".join(w for i, w in enumerate(words) if groups[i] == g)[:150])
for name in ["python", "java", "css", "git", "pandas", "mysql", "c++"]:
    i = words.index(name)
    print(name, weight[i], *(words[j] for j in neighbors[i]))
with open("layout.tsv", "w") as f:
    for i, word in enumerate(words):
        print(
            word,
            *np.rint(xy[i] * 65535).astype(int),
            groups[i],
            int(freq[i]),
            round(weight[i], 4),
            sep="\t",
            file=f,
        )
