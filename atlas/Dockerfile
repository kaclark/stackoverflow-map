FROM python:3.13-slim@sha256:8ecf205d1da0963036b80808e1d91b2a92c6eb305ecf9e663b5b4934e33d0f1f
WORKDIR /opt/atlas
RUN apt-get update && apt-get install -y --no-install-recommends g++ && rm -rf /var/lib/apt/lists/*
RUN pip install --no-cache-dir --only-binary=:all: numpy==2.6.0 scipy==1.18.1 scikit-learn==1.7.2
COPY index.cpp .
RUN g++ -std=c++17 -Wall -O3 index.cpp -o /usr/local/bin/index-zim
COPY embed.py verify.py stop.txt build.sh ./
ENV OMP_NUM_THREADS=3 OPENBLAS_NUM_THREADS=2
CMD ["sh","build.sh"]
