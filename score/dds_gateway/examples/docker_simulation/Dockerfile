FROM ubuntu:22.04

# Prevent interactive prompts (like timezone/keyboard config) during package installation
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /app

# Copy configuration files from the folder into the container's /app/ folder
COPY . /app/

# Put the logging config exactly where mw::log looks for it
COPY ecu_logging_config.json /etc/ecu_logging_config.json

# Install libatomic and killall (via psmisc)
RUN apt-get update && \
    apt-get install -y --no-install-recommends libatomic1 psmisc && \
    rm -rf /var/lib/apt/lists/*

# Keep the container running in the background
CMD ["tail", "-f", "/dev/null"]
