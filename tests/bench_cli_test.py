#!/usr/bin/env python3
import os
import subprocess
import sys
import tempfile
import time

binary = sys.argv[1]
with tempfile.TemporaryDirectory() as d:
    first, second, image = (os.path.join(d, n) for n in ('first.bench', 'second.bench', 'report.png'))
    command = [binary, 'bench', '--interval', '0.1', '--output', first, '--image', image,
               '--scenario', 'repeatable workload', '--', '/bin/sleep', '0.4']
    result = subprocess.run(command, capture_output=True, text=True, timeout=20)
    assert result.returncode == 0, result.stderr
    assert 'CPU time' in result.stdout and os.path.getsize(image) > 100
    result = subprocess.run([binary, 'bench', '--repeat', '2', '--interval', '0.1', '--output', second,
                             '--scenario', 'repeatable workload', '--', '/bin/sleep', '0.3'],
                            capture_output=True, text=True, timeout=20)
    assert result.returncode == 0 and 'median of 2' in result.stdout, (result.stdout, result.stderr)
    result = subprocess.run([binary, 'bench', 'compare', first, second], capture_output=True, text=True)
    assert result.returncode == 0 and 'BENCHMARK COMPARISON' in result.stdout and 'Peak memory' in result.stdout
    result = subprocess.run([binary, 'bench', '--output', os.path.join(d, 'failed.bench'), '--', '/usr/bin/false'], capture_output=True, text=True, timeout=20)
    assert result.returncode == 1 and 'Command exit   1' in result.stdout
    child = subprocess.Popen(['/bin/sleep', '4'])
    try:
        result = subprocess.run([binary, 'bench', '--pid', str(child.pid), '--no-prompt', '--duration', '0.5',
                                 '--interval', '0.1', '--output', os.path.join(d, 'app.bench')], capture_output=True, text=True, timeout=20)
        assert result.returncode == 0 and 'app / timed' in result.stdout, (result.stdout, result.stderr)
    finally:
        child.terminate()
        child.wait()
    result = subprocess.run([binary, 'bench', '--pid', 'nope'], capture_output=True, text=True)
    assert result.returncode == 2
print('benchmark CLI tests passed')
