# Runs inside the engine. Every check logs "TEST ok|FAIL <name>"; the scene
# that follows is for screenshots, input and frame timing.
$fails = 0
def check(name)
  r = yield
  ok = r ? true : false
  $fails += 1 unless ok
  System.puts("TEST #{ok ? 'ok' : 'FAIL'} #{name}#{ok ? '' : " (got #{r.inspect})"}")
rescue Exception => e
  $fails += 1
  System.puts("TEST FAIL #{name}: #{e.class}: #{e.message} @ #{(e.backtrace || []).first(3).join(' < ')}")
end

check('ruby 3.1') { RUBY_VERSION.start_with?('3.1') }
check('zlib') { Zlib::Inflate.inflate(Zlib::Deflate.deflate('abc' * 1000)) == 'abc' * 1000 }
check('json') { require 'json'; JSON.parse(JSON.generate({ 'a' => [1, 2.5, nil, "é"] })) == { 'a' => [1, 2.5, nil, "é"] } }
check('stringio') { require 'stringio'; StringIO.new("a\nb").readlines.size == 2 }
check('digest') { require 'digest'; Digest::MD5.hexdigest('a') == '0cc175b9c0f1b6a831c399e269772661' }
check('date') { require 'date'; (Date.new(2024, 3, 1) - 1).day == 29 }
check('strscan') { require 'strscan'; StringScanner.new('abc').scan(/ab/) == 'ab' }
check('set') { require 'set'; Set.new([1, 1, 2]).size == 2 }
check('encodings') { "\x82\xA0".dup.force_encoding('Shift_JIS').encode('UTF-8') == 'あ' && "\xE9".dup.force_encoding('Windows-1252').encode('UTF-8') == 'é' }
check('utf-16') { 'é'.encode('UTF-16LE').bytes == [0xE9, 0] }
check('fiber') { f = Fiber.new { |x| 3.times { |i| x = Fiber.yield(x + i) }; :done }; [f.resume(1), f.resume(1), f.resume(1), f.resume(1)] == [1, 2, 3, :done] }
check('100 fibers + gc') { fs = Array.new(100) { |i| Fiber.new { a = "s#{i}" * 50; Fiber.yield; a.size } }; fs.each(&:resume); GC.start; fs.each_with_index.all? { |f, i| f.resume == "s#{i}".size * 50 } }
check('enumerator next') { e = [1, 2, 3].each; [e.next, e.next, e.next] == [1, 2, 3] }
check('thread') { Thread.new { sleep 0.01; 42 }.value == 42 }
check('deep recursion raises') { def rec(n) = rec(n + 1); begin; rec(0); false; rescue SystemStackError; true; end }
check('gc stress') { a = nil; 60.times { a = Array.new(20_000) { |i| "x#{i}" } }; GC.start; a[19_999] == 'x19999' }
check('bignum') { (2**200).to_s.size == 61 }
check('float format') { format('%.3f|%05d|%s', 1.0005, 42, 1.1) == '1.000|00042|1.1' || format('%.3f|%05d|%s', 1.0005, 42, 1.1) == '1.001|00042|1.1' }
check('time') { Time.now.year >= 2024 && Time.now.strftime('%Y').to_i >= 2024 }
check('local time') { t = Time.now; u = Time.local(t.year, t.month, t.day, t.hour, t.min, t.sec); (t - u).between?(0, 1) && t.hour == (t.to_i + t.utc_offset) / 3600 % 24 }
check('time zone') { [Time.at(0), Time.local(2024, 1, 1), Time.local(2030, 7, 1)].all? { |t| t.utc_offset == Time.now.utc_offset && t.zone.is_a?(String) } }
check('marshal time') { t = Time.now; u = Marshal.load(Marshal.dump(t)); u == t && u.hour == t.hour }
System.puts("TEST time zone is #{Time.now.utc_offset / 3600.0} h, #{Time.now}")
check('rand') { Random.new(42).rand(1000) == 102 && rand != rand }
check('marshal') { Marshal.load(Marshal.dump({ a: Table.new(3, 3, 3), b: Color.new(1, 2, 3), c: Tone.new(1, 2, 3, 4) }))[:b].green == 2 }
check('write file') { File.open('save_test.bin', 'wb') { |f| Marshal.dump([1, 'é'], f) }; File.open('save_test.bin', 'rb') { |f| Marshal.load(f) } == [1, 'é'] }
check('rename + delete') { File.rename('save_test.bin', 'save_test2.bin'); ok = File.exist?('save_test2.bin') && !File.exist?('save_test.bin'); File.delete('save_test2.bin'); ok && !File.exist?('save_test2.bin') }
check('mkdir + glob') { Dir.mkdir('tmpd') unless Dir.exist?('tmpd'); File.write('tmpd/a.txt', 'x'); Dir.glob('tmpd/*').size == 1 && Dir.entries('tmpd').include?('a.txt') }
check('dir listing') { Dir.entries('Graphics/Pictures').size >= 1 && Dir.get('Graphics/Pictures').size >= 1 rescue Dir.entries('Graphics/Pictures').size >= 1 }
check('data dir') { File.open(System.data_directory + '/x.dat', 'wb') { |f| f.write('1') }; File.size(System.data_directory + '/x.dat') == 1 }
check('load_data') { load_data('Data/Scripts.rxdata').size == 1 }
check('case insensitive bitmap') { Bitmap.new('graphics/tilesets/SET').width == 256 }
check('accented file') { Bitmap.new('Graphics/Pictures/Été').width == 64 }
check('picture kept after dispose') { n = 'Graphics/Pictures/Été'; b = Bitmap.new('Graphics/Tilesets/set'); c = b.get_pixel(40, 40); b.dispose; b = Bitmap.new('Graphics/Tilesets/set'); ok = b.get_pixel(40, 40) == c && b.width == 256; b.fill_rect(b.rect, Color.new(1, 2, 3)); b.dispose; b = Bitmap.new('Graphics/Tilesets/set'); ok && b.get_pixel(40, 40) == c && Bitmap.new(n).width == 64 }
check('file lookups') { File.exist?('Graphics/Pictures/Été.png') && !File.exist?('Graphics/Tilesets/none.png') && File.directory?('Graphics/Tilesets') && File.size('Graphics/Tilesets/set.png') > 50 && !File.exist?('Game.rgssad') }
check('file made in Graphics') { File.write('Graphics/new.txt', 'x'); ok = File.exist?('Graphics/new.txt'); File.delete('Graphics/new.txt'); ok && !File.exist?('Graphics/new.txt') }
check('GC.start') { GC.start; GC.start(full_mark: false); GC.start(full_mark: true, immediate_sweep: true); true }
check('missing bitmap raises') { begin; Bitmap.new('Graphics/nope'); false; rescue StandardError; true; end }
check('bitmap get_pixel') { b = Bitmap.new(8, 8); b.fill_rect(0, 0, 8, 8, Color.new(10, 20, 30)); c = b.get_pixel(3, 3); [c.red, c.green, c.blue] == [10, 20, 30] }
check('set_pixel') { b = Bitmap.new(8, 8); b.set_pixel(1, 2, Color.new(200, 100, 50, 255)); c = b.get_pixel(1, 2); [c.red, c.green, c.blue, c.alpha] == [200, 100, 50, 255] }
check('blt + stretch_blt') do
  a = Bitmap.new(16, 16); a.fill_rect(0, 0, 16, 16, Color.new(255, 0, 0)); b = Bitmap.new(32, 32)
  b.blt(0, 0, a, a.rect); b.stretch_blt(Rect.new(16, 16, 16, 16), a, Rect.new(0, 0, 8, 8))
  b.get_pixel(4, 4).red == 255 && b.get_pixel(24, 24).red == 255 && b.get_pixel(24, 4).alpha.zero?
end
check('text size') { b = Bitmap.new(200, 40); s = b.text_size('Hello Vita'); s.width > 20 && s.height > 8 }
check('draw_text') { b = Bitmap.new(200, 40); b.draw_text(0, 0, 200, 40, 'Héllo'); (0...200).any? { |x| (0...40).any? { |y| b.get_pixel(x, y).alpha > 0 } } }
check('hue change') { b = Bitmap.new(8, 8); b.fill_rect(b.rect, Color.new(255, 0, 0)); b.hue_change(120); c = b.get_pixel(2, 2); c.green > 200 && c.red < 60 }
check('raw_data') { b = Bitmap.new(4, 4); b.fill_rect(b.rect, Color.new(1, 2, 3)); d = b.raw_data; d.bytesize == 64 && d.getbyte(1) == 2 }
check('big tileset 256x8192') { b = Bitmap.new(256, 8192); b.fill_rect(0, 8000, 32, 32, Color.new(9, 9, 9)); b.get_pixel(1, 8001).red == 9 rescue $!.message }
check('200 bitmaps') { a = Array.new(200) { Bitmap.new(64, 64) }; a.each { |b| b.fill_rect(b.rect, Color.new(5, 6, 7)) }; r = a.last.get_pixel(1, 1).blue == 7; a.each(&:dispose); r }
check('snap_to_bitmap') { Graphics.snap_to_bitmap.width == Graphics.width }
check('audio se wav') { Audio.se_play('Audio/SE/beep', 80, 100); true }
check('audio bgm ogg') { t = System.uptime; Audio.bgm_play('Audio/BGM/tone', 80, 100); n = 0; (Graphics.update; n += 1) while Audio.bgm_pos <= 0 && n < 200; System.puts(format('TEST bgm started after %d frames, %.2f s, pos %.2f', n, System.uptime - t, Audio.bgm_pos)); a = Audio.bgm_pos; 40.times { Graphics.update }; b = Audio.bgm_pos; System.puts(format('TEST bgm advanced %.2f s in 40 frames', b - a)); n < 200 && b > a }
def plays?(name)
  Audio.bgm_play(name, 80, 100)
  n = 0
  (Graphics.update; n += 1) while Audio.bgm_pos <= 0 && n < 200
  System.puts("TEST #{name} started after #{n} frames")
  n < 200
end
check('audio bgm wav') { plays?('Audio/BGM/wave') }
check('audio bgm mp3') { plays?('Audio/ME/jingle') }
check('audio bgm midi') { !File.exist?('soundfont.sf2') || plays?('Audio/BGM/song') }
check('audio me') { Audio.me_play('Audio/ME/jingle', 80, 100); 10.times { Graphics.update }; Audio.me_stop; true }
check('jpg') { b = Bitmap.new('Graphics/Pictures/photo'); b.width == 64 && b.get_pixel(5, 5).alpha == 255 }
check('gif') { b = Bitmap.new('Graphics/Pictures/anim'); b.animated? && b.frame_count == 10 }
check('long gif, decoded while it plays') do
  b = Bitmap.new('Graphics/Pictures/long')
  look = ->(i) { b.goto_and_stop(i); s = Sprite.new; s.bitmap = b; Graphics.update; r = Graphics.snap_to_bitmap.raw_data.hash; s.dispose; r }
  first, tenth, last = look[0], look[10], look[29]
  c = b.clone
  r = b.frame_count == 30 && [first, tenth, last].uniq.size == 3 && look[0] == first && look[10] == tenth && c.frame_count == 30
  b.dispose; c.dispose
  r
end
check('audio fade') { Audio.bgm_fade(200); 5.times { Graphics.update }; Audio.bgm_play('Audio/BGM/tone', 60, 100); true }
System.puts("TEST summary: #{$fails} failure(s)")
print('Message à confirmer avec croix : ' + 'un texte assez long pour passer à la ligne. ' * 3)
System.puts('TEST message closed')

# --- a map like scene
Graphics.resize_screen(512, 384)
Graphics.frame_rate = 40
map = Table.new(40, 40, 3)
40.times { |x| 40.times { |y| map[x, y, 0] = 384 + (x + y) % 4; map[x, y, 1] = 48 if (12..15).cover?(x) && (6..9).cover?(y) } }
vp = Viewport.new(0, 0, 512, 384)
tm = Tilemap.new(vp)
tm.tileset = Bitmap.new('Graphics/Tilesets/set')
tm.autotiles[0] = Bitmap.new('Graphics/Autotiles/water')
tm.map_data = map
prio = Table.new(384 + 128)
tm.priorities = prio
fog = Plane.new(vp)
fog.bitmap = Bitmap.new('Graphics/Fogs/fog')
fog.z = 3000
fog.opacity = 120
hero = Sprite.new(vp)
hero.bitmap = Bitmap.new('Graphics/Characters/hero')
hero.z = 500
hero.src_rect.set(0, 0, 32, 48)
hx = 240; hy = 160; dir = 0; frame = 0
win = Window.new
win.windowskin = Bitmap.new('Graphics/Windowskins/skin')
win.x = 0; win.y = 288; win.width = 512; win.height = 96; win.z = 9000
win.contents = Bitmap.new(480, 64)
win.contents.font.size = 24
win.contents.draw_text(0, 0, 480, 32, "Tests: #{$fails} échec(s) - éàçÉ œ")
Graphics.freeze
Graphics.transition(20, 'Graphics/Transitions/wipe')
last = {}
t0 = System.uptime
n = 0
KEYS = { c: Input::C, b: Input::B, a: Input::A, x: Input::X, y: Input::Y, z: Input::Z, l: Input::L, r: Input::R }
loop do
  Graphics.update
  Input.update
  n += 1
  if n == 200
    System.puts(format('TEST fps %.1f', n / (System.uptime - t0)))
    t0 = System.uptime
    n = 0
  end
  d = Input.dir4
  if d > 0
    dir = d / 2 - 1
    hx += { 4 => -3, 6 => 3 }.fetch(d, 0)
    hy += { 8 => -3, 2 => 3 }.fetch(d, 0)
    frame = (frame + 1) % 32
  end
  hero.x = hx; hero.y = hy
  hero.src_rect.set((frame / 8) * 32, dir * 48, 32, 48)
  tm.ox = hx / 2; tm.oy = hy / 2
  fog.ox += 1
  tm.update
  win.update
  KEYS.each do |k, code|
    next unless Input.trigger?(code)
    System.puts("INPUT #{k}")
    win.contents.fill_rect(0, 32, 480, 32, Color.new(0, 0, 0, 0))
    win.contents.draw_text(0, 32, 480, 32, "Bouton : #{k.to_s.upcase}")
    Audio.se_play('Audio/SE/beep', 80, 100)
  end
end
