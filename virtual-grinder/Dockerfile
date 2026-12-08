# The virtual grinder's container: Debian 13, as ../programs/test.sh builds on, with what our programs build with and
# what the simulators run on. Nothing of the grinder's.
FROM debian:trixie-slim
RUN apt-get update -qq && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends \
	g++ gcc cmake make linux-libc-dev git ca-certificates libprotobuf-c-dev nlohmann-json3-dev libsqlite3-dev libssl-dev \
	patch python3 procps && rm -rf /var/lib/apt/lists/*
