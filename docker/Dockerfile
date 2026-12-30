# Builds, tests and installs ECScope in an Ubuntu that has nothing, with the packages and the commands of the README.
# Whoever does not want to install anything can use the image:
#
#   docker build --file docker/Dockerfile --tag ecscope .
#   docker run --rm ecscope

FROM ubuntu:24.04@sha256:541f4bc68ba6724c7bbf055e3f8e9fd1be134f690a5521a22e7904249ed82f09 AS ubuntu
# That image may be older than the last security fixes.
RUN apt-get update && apt-get upgrade --yes && rm -rf /var/lib/apt/lists/*

FROM ubuntu AS build
COPY scripts/ubuntu-packages.txt /tmp/
# Without ca-certificates, which any other Ubuntu has, Git does not download GoogleTest.
RUN apt-get update \
  && xargs -a /tmp/ubuntu-packages.txt apt-get install --yes --no-install-recommends ca-certificates
USER ubuntu
# The old builder of Docker, which is the one that Ubuntu installs, would create the folder of WORKDIR as root.
RUN mkdir /home/ubuntu/ecscope
WORKDIR /home/ubuntu/ecscope
COPY --chown=ubuntu:ubuntu . .
RUN cmake --preset release \
  && cmake --build --preset release \
  && ctest --preset release \
  && cmake --install build/release --prefix /home/ubuntu/installed

FROM ubuntu
COPY --from=build /home/ubuntu/installed /usr/local
# The user "ubuntu". Kubernetes only believes that it is not root if it sees the number.
USER 1000:1000
CMD ["ecscope_console"]
