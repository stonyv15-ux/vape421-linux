#!/bin/sh
set -eu
bundle_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ -n "${JAVA_HOME:-}" ]; then
    java="$JAVA_HOME/bin/java"
else
    java=$(command -v java) || { echo 'A full JDK is required.' >&2; exit 1; }
fi
classpath="$bundle_dir/Vape421Injector.jar"
# Java 8 exposes Attach API in tools.jar; newer JDKs expose it as jdk.attach.
if [ -n "${JAVA_HOME:-}" ] && [ -f "$JAVA_HOME/lib/tools.jar" ]; then
    classpath="$classpath:$JAVA_HOME/lib/tools.jar"
fi
exec "$java" -cp "$classpath" gg.vape.launcher.LinuxInjector "$@"
