# The toolchain for building Core3 and running the local test server in a container.
# No source in the image: dev.sh keeps the checkout, the compiler cache and the test
# server's data in Docker volumes. Same base, compiler and libraries as the server
# image, so what builds here builds there.
ARG DEBIAN_RELEASE=bookworm
FROM debian:${DEBIAN_RELEASE}

ARG CLANG_VERSION=19
ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8

RUN set -eux; \
    for i in 1 2 3 4 5 6 7 8; do mkdir -p /usr/share/man/man$i; done; \
    apt-get update; \
    apt-get install -y --no-install-recommends \
        ca-certificates wget gnupg lsb-release software-properties-common git; \
    wget -qO /tmp/llvm.sh https://apt.llvm.org/llvm.sh; \
    bash /tmp/llvm.sh ${CLANG_VERSION}; \
    apt-get install -y --no-install-recommends \
        cmake ninja-build make ccache gdb \
        default-jre-headless \
        libdb5.3-dev \
        lua5.3 liblua5.3-dev \
        libmariadb-dev libmariadb-dev-compat mariadb-client \
        libssl-dev zlib1g-dev \
        libboost-all-dev \
        libjemalloc-dev \
        libcpprest-dev \
        libncurses-dev libreadline-dev \
        python3 procps curl openssl; \
    ln -sf /usr/bin/clang-${CLANG_VERSION} /usr/local/bin/clang; \
    ln -sf /usr/bin/clang++-${CLANG_VERSION} /usr/local/bin/clang++; \
    rm -rf /var/lib/apt/lists/* /tmp/llvm.sh; \
    git config --system --add safe.directory '*'

# The paths the skills and qa.py name: ~/magaoidh-swg/swgemu-Core3 and ~/swg-test.
# No "src/" above MMOCoreORB: the IDL build derives its autogen paths from the absolute path.
ENV HOME=/home/dev \
    CCACHE_DIR=/ccache \
    CCACHE_MAXSIZE=8G
RUN mkdir -p /home/dev/magaoidh-swg /home/dev/swg-test /ccache
WORKDIR /home/dev/magaoidh-swg
