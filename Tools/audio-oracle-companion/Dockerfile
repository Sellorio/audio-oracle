FROM fedora:45 AS dependencies
RUN dnf -q -y --disablerepo=updates --setopt=install_weak_deps=False install gcc-c++ pkgconf-pkg-config qt6-qtwebengine-devel libyaml-devel dejavu-sans-fonts && dnf clean all && rpm -q qt6-qtwebengine qt6-qtbase libyaml
WORKDIR /app

FROM dependencies AS build
COPY icon.png resources.qrc config.yml ./
RUN /usr/lib64/qt6/libexec/rcc --compress-algo zstd resources.qrc -o resources.cpp && \
    g++ -c resources.cpp -o resources.o
COPY src/ src/
RUN g++ -O2 -s -std=c++20 -Wall -Wextra src/main.cpp resources.o -o audio-oracle-companion \
        $(pkg-config --cflags --libs Qt6WebEngineWidgets yaml-0.1)
COPY test/ test/
RUN g++ -std=c++20 -Wall -Wextra test/smoke.cpp resources.o -o smoke $(pkg-config --cflags --libs Qt6WebEngineWidgets yaml-0.1)
# The development package includes a resource missing from stock Aurora DX.
# Test both configurations in the disposable build stage.
RUN --network=none export QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1 QTWEBENGINE_DISABLE_SANDBOX=1 \
    XDG_DATA_HOME=/tmp/test-data XDG_CACHE_HOME=/tmp/test-cache && \
    ./smoke && mv /usr/share/qt6/resources/qtwebengine_devtools_resources.pak /tmp/system-devtools.pak && \
    ./smoke seed /tmp/export.txt && rm /tmp/export.txt && ./smoke restart /tmp/export.txt && \
    printf '.youtube.com\tTRUE\t/\tTRUE\t2200000000\tInjected\texternal-edit\n' > /tmp/export.txt && \
    ./smoke changed /tmp/export.txt && ./smoke incomplete /tmp/export.txt

FROM scratch AS release
COPY --from=build /app/audio-oracle-companion /app/config.yml /
