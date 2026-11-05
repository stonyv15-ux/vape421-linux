"""Exercise real embedded payload loading, JVMTI and Attach API, without Minecraft."""
import pathlib
import subprocess
import sys
import tempfile

java, javac, payload, library, injector = sys.argv[1:]
sources = pathlib.Path(__file__).parent / 'java'
with tempfile.TemporaryDirectory(prefix='vape421-smoke-') as directory:
    subprocess.run([javac, '-d', directory, *map(str, sources.rglob('*.java'))], check=True)
    for startup in (True, False):
        command = [java, '-Xcheck:jni']
        if startup:
            command.append('-agentpath:' + str(pathlib.Path(library).resolve()))
        command += ['-cp', directory, 'AgentSmoke']
        target = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            # The process has a 30-second deadline of its own; CTest also bounds this test.
            prefix = []
            while True:
                first = target.stdout.readline()
                if first.startswith('READY '):
                    break
                if not first:
                    raise AssertionError((''.join(prefix), target.communicate(timeout=35)))
                prefix.append(first)
            if not startup:
                subprocess.run([java, '-cp', injector, 'gg.vape.launcher.LinuxInjector',
                                first.split()[1], library], check=True, timeout=15)
            output, errors = target.communicate(timeout=35)
            output = ''.join(prefix) + output
            print(('startup' if startup else 'attach') + ': ' + first + output + errors)
            assert target.returncode == 0 and 'SMOKE PASSED' in output
            assert 'WARNING in native method' not in output + errors
            assert 'FATAL ERROR in native method' not in output + errors
        finally:
            if target.poll() is None:
                target.kill()
                target.communicate()
