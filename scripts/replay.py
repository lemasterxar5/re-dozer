"""replay.py <keys> <out.pad> <frames> [menu script]: GBA key recording to Switch buttons, then menu steps.
Steps: names below pressed 4 pictures each and released 12; a number waits; 'play:N' goes on with the recording."""
import struct, sys
B = dict(A=0, B=1, X=2, Y=3, L3=4, R3=5, L=6, R=7, PLUS=10, MINUS=11, LEFT=12, UP=13, RIGHT=14, DOWN=15)
GBA = [0, 1, 11, 10, 14, 12, 13, 15, 7, 6]
raw = open(sys.argv[1], 'rb').read()
keys = struct.unpack('<%dH' % (len(raw) // 2), raw)
conv = lambda k: sum(1 << GBA[i] for i in range(10) if k >> i & 1)
n = int(sys.argv[3]); out = [conv(k) for k in keys[:n]]; marks = []
for step in sys.argv[4:]:
    marks.append((len(out), step))
    if step.startswith('play:'): c = int(step[5:]); out += [conv(k) for k in keys[n:n + c]]; n += c
    elif step.startswith('from:'): n = int(step[5:])
    elif step.isdigit(): out += [0] * int(step)
    else: out += [1 << B[step]] * 4 + [0] * 12
open(sys.argv[2], 'wb').write(struct.pack('<%dI' % len(out), *out))
print(len(out), 'pictures', ' '.join('%d:%s' % m for m in marks))
