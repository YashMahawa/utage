#!/usr/bin/env python3
"""A pretend MPRIS player for testing. Run it on a private bus:
   dbus-run-session -- sh -c 'tests/fake_player.py cover.png & utage --show'
Commands on stdin: play, pause, next, seek N, blank, quit."""
import sys, time, threading
import gi
from gi.repository import Gio, GLib
XML = """<node><interface name='org.mpris.MediaPlayer2'><property name='Identity' type='s' access='read'/><property name='CanQuit' type='b' access='read'/></interface>
<interface name='org.mpris.MediaPlayer2.Player'><method name='PlayPause'/><method name='Play'/><method name='Pause'/><method name='Next'/><method name='Previous'/>
<method name='Seek'><arg type='x' direction='in'/></method><method name='SetPosition'><arg type='o' direction='in'/><arg type='x' direction='in'/></method>
<signal name='Seeked'><arg type='x'/></signal>
<property name='PlaybackStatus' type='s' access='read'/><property name='Metadata' type='a{sv}' access='read'/><property name='Position' type='x' access='read'/>
<property name='Volume' type='d' access='readwrite'/><property name='Shuffle' type='b' access='readwrite'/><property name='LoopStatus' type='s' access='readwrite'/><property name='Rate' type='d' access='read'/>
<property name='CanGoNext' type='b' access='read'/><property name='CanGoPrevious' type='b' access='read'/><property name='CanSeek' type='b' access='read'/><property name='CanControl' type='b' access='read'/><property name='CanPlay' type='b' access='read'/><property name='CanPause' type='b' access='read'/></interface></node>"""
name = sys.argv[1]; songs = [s.split('|') for s in sys.argv[2:]]  # title|artist|seconds|cover path
S = dict(i=0, play=True, pos=0.0, t=time.monotonic(), vol=0.6, shuf=False, loop='None')
def pos(): return S['pos'] + (time.monotonic() - S['t'] if S['play'] else 0)
def setpos(p): S['pos'] = max(0, p); S['t'] = time.monotonic()
def meta():
    if S.get('blank'): return GLib.Variant('a{sv}', {})
    t, a, l, c, *album = songs[S['i']]
    if S.get('late'): c = ''
    d = {'mpris:trackid': GLib.Variant('o', f"/t/{S['i']}"), 'xesam:title': GLib.Variant('s', t), 'xesam:artist': GLib.Variant('as', [a]), 'mpris:length': GLib.Variant('x', int(float(l) * 1e6))}
    if album: d['xesam:album'] = GLib.Variant('s', album[0])
    if c: d['mpris:artUrl'] = GLib.Variant('s', 'file://' + c)
    return GLib.Variant('a{sv}', d)
def get(prop):
    return {'Identity': lambda: GLib.Variant('s', name), 'CanQuit': lambda: GLib.Variant('b', False), 'PlaybackStatus': lambda: GLib.Variant('s', 'Playing' if S['play'] else 'Paused'), 'Metadata': meta,
            'Position': lambda: GLib.Variant('x', int(pos() * 1e6)), 'Volume': lambda: GLib.Variant('d', S['vol']), 'Shuffle': lambda: GLib.Variant('b', S['shuf']), 'LoopStatus': lambda: GLib.Variant('s', S['loop']), 'Rate': lambda: GLib.Variant('d', 1.0)}.get(prop, lambda: GLib.Variant('b', True))()
con = Gio.bus_get_sync(Gio.BusType.SESSION)
P = 'org.mpris.MediaPlayer2.Player'
def changed(*props): con.emit_signal(None, '/org/mpris/MediaPlayer2', 'org.freedesktop.DBus.Properties', 'PropertiesChanged', GLib.Variant('(sa{sv}as)', (P, {p: get(p) for p in props}, [])))
def seeked(): con.emit_signal(None, '/org/mpris/MediaPlayer2', P, 'Seeked', GLib.Variant('(x)', (int(pos() * 1e6),)))
def do(m, a=()):
    print('call', m, *a, flush=True)
    S['blank'] = m == 'Blank'
    if m == 'Blank': S['play'] = False; changed('PlaybackStatus', 'Metadata')
    if m in ('PlayPause', 'Play', 'Pause'): p = pos(); S['play'] = {'Play': True, 'Pause': False}.get(m, not S['play']); setpos(p); changed('PlaybackStatus')
    elif m in ('Next', 'Previous'): S['i'] = (S['i'] + (1 if m == 'Next' else -1)) % len(songs); S['play'] = True; S['late'] = 'late' in name; S['late'] and GLib.timeout_add(90, lambda: S.update(late=False) or changed('Metadata')); setpos(0); changed('Metadata', 'PlaybackStatus'); seeked()
    elif m == 'Seek': setpos(pos() + a[0] / 1e6); seeked()
    elif m == 'SetPosition':
        if 'slow' in name: GLib.timeout_add(1600, lambda: setpos(a[1] / 1e6 - 0.3) or seeked())  # late and a little early, like some web players
        else: setpos(a[1] / 1e6); seeked()
def call(c, s, p, i, m, args, inv): do(m, args.unpack()); inv.return_value(None)
def setp(c, s, p, i, k, v):
    if k == 'Volume' and 'chromium' in name: print('ignored volume', flush=True); return True
    S[{'Volume': 'vol', 'Shuffle': 'shuf', 'LoopStatus': 'loop'}[k]] = v.unpack(); print('set', k, v.unpack(), flush=True); changed(k); return True
for i in Gio.DBusNodeInfo.new_for_xml(XML).interfaces: con.register_object('/org/mpris/MediaPlayer2', i, call, lambda c, s, p, i, k: get(k), setp)
Gio.bus_own_name_on_connection(con, 'org.mpris.MediaPlayer2.' + name.replace(' ', ''), 0, None, None)
def stdin():
    for l in sys.stdin:
        w = l.split()
        if not w: continue
        GLib.idle_add(lambda w=w: (loop.quit() if w[0] == 'quit' else do({'play': 'Play', 'pause': 'Pause', 'next': 'Next', 'seek': 'SetPosition', 'blank': 'Blank'}[w[0]], ('/', float(w[1]) * 1e6) if w[0] == 'seek' else ())) and None)
threading.Thread(target=stdin, daemon=True).start()
loop = GLib.MainLoop(); loop.run()
