# Built from the repository root, see compose.yaml.
FROM ubuntu:24.04 AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    cmake g++ libopenmpi-dev make
COPY . /opt/psnappy
WORKDIR /opt/psnappy
RUN cmake -S parallel -B build/parallel -DPSNAPPY_BUILD_TESTS=OFF \
  && cmake --build build/parallel -j --target psnappy

FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends \
    openmpi-bin python3-venv \
  && rm -rf /var/lib/apt/lists/*
WORKDIR /opt/psnappy
COPY parallel/requirements.txt parallel/
RUN python3 -m venv /opt/venv \
  && /opt/venv/bin/pip install --no-cache-dir -r parallel/requirements.txt
COPY testdata testdata
COPY parallel/tools parallel/tools
COPY parallel/web parallel/web
COPY --from=build /opt/psnappy/build/parallel/bin/psnappy build/parallel/bin/
ENV PATH=/opt/psnappy/parallel/tools:/opt/venv/bin:$PATH \
    PYTHONDONTWRITEBYTECODE=1 MPLCONFIGDIR=/tmp/matplotlib
# Normal runs use the user below. These let the command line also write files for
# a root user of the host, which Open MPI would refuse.
ENV OMPI_ALLOW_RUN_AS_ROOT=1 OMPI_ALLOW_RUN_AS_ROOT_CONFIRM=1
USER ubuntu
EXPOSE 8080
# The port is published on the local address only, see compose.yaml.
CMD ["python3", "parallel/web/server.py", "--host", "0.0.0.0"]
