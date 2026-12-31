#!/usr/bin/env ruby
# Generates a small RGSS1 project that exercises what a game needs from the
# engine: static Ruby extensions, encodings, fibers, files, graphics, audio.
# All of its content is synthetic. Usage: make_project.rb <output dir>
require 'zlib'
require 'fileutils'

out = ARGV[0] or abort 'usage: make_project.rb <output dir>'
%w[Data Graphics/Tilesets Graphics/Autotiles Graphics/Characters Graphics/Pictures
   Graphics/Windowskins Graphics/Fogs Graphics/Transitions Audio/BGM Audio/SE Fonts].each { |d| FileUtils.mkdir_p("#{out}/#{d}") }

def png(path, w, h)
  raw = String.new(capacity: h * (w * 4 + 1))
  h.times do |y|
    raw << 0
    w.times { |x| raw << yield(x, y).pack('C4') }
  end
  chunk = ->(t, d) { [d.bytesize].pack('N') + t + d + [Zlib.crc32(t + d)].pack('N') }
  File.binwrite(path, "\x89PNG\r\n\x1a\n".b + chunk['IHDR', [w, h, 8, 6, 0, 0, 0].pack('NNC5')] +
                      chunk['IDAT', Zlib.deflate(raw)] + chunk['IEND', ''])
end

TILES = [[80, 170, 80], [120, 120, 130], [170, 130, 80], [60, 60, 150]]
png("#{out}/Graphics/Tilesets/set.png", 256, 512) do |x, y|
  r, g, b = TILES[((x / 32) + (y / 32) * 8) % 4]
  edge = (x % 32).zero? || (y % 32).zero? ? 30 : 0
  [r - edge, g - edge, b - edge, 255]
end
png("#{out}/Graphics/Autotiles/water.png", 96 * 4, 128) do |x, y|
  [40, 90 + (x / 96) * 30, 200, ((x + y) % 7).zero? ? 200 : 255]
end
png("#{out}/Graphics/Characters/hero.png", 128, 192) do |x, y|
  inside = ((x % 32) - 16).abs < 9 && (y % 48) > 8
  inside ? [230, 60 + (y / 48) * 50, 60 + (x / 32) * 40, 255] : [0, 0, 0, 0]
end
png("#{out}/Graphics/Pictures/Été.png", 64, 64) { |x, y| [x * 4, y * 4, 128, 255] }
png("#{out}/Graphics/Windowskins/skin.png", 192, 128) do |x, y|
  if x < 128 then [20, 30, 90 + y, 220]
  elsif y < 64 then (x < 136 || x > 183 || y < 8 || y > 55) ? [240, 240, 255, 255] : [0, 0, 0, 0]
  else [255, 255, 255, 120] end
end
png("#{out}/Graphics/Fogs/fog.png", 128, 128) { |x, y| [255, 255, 255, ((Math.sin(x / 20.0) + Math.cos(y / 20.0)) * 30 + 60).to_i] }
png("#{out}/Graphics/Transitions/wipe.png", 512, 384) { |x, _| v = x / 2; [v, v, v, 255] }

# A one second 440 Hz tone, and a longer one for the BGM (converted to ogg by the caller)
def wav(path, secs, freq)
  rate = 22050
  pcm = Array.new((rate * secs).to_i) { |i| (Math.sin(i * freq * 2 * Math::PI / rate) * 9000).to_i }.pack('s<*')
  File.binwrite(path, "RIFF#{[36 + pcm.bytesize].pack('V')}WAVEfmt #{[16, 1, 1, rate, rate * 2, 2, 16].pack('VvvVVvv')}data#{[pcm.bytesize].pack('V')}#{pcm}")
end
wav("#{out}/Audio/SE/beep.wav", 0.3, 880)
wav("#{out}/Audio/BGM/tone.wav", 4, 440)

# The other formats games ship
midi = [[0, 0xC0, 0], [0, 0x90, 60, 100], [96, 0x80, 60, 0], [0, 0x90, 67, 100], [120, 0x80, 67, 0], [0, 0xFF, 0x2F, 0]].flatten.pack('C*') * 1
File.binwrite("#{out}/Audio/BGM/song.mid", 'MThd' + [6, 0, 1, 48].pack('Nn3') + 'MTrk' + [midi.bytesize].pack('N') + midi)
FileUtils.mkdir_p("#{out}/Audio/ME")
ff = ->(*a) { system('ffmpeg', '-loglevel', 'error', '-y', *a) or abort 'ffmpeg is needed' }
ff['-i', "#{out}/Audio/BGM/tone.wav", '-c:a', 'libvorbis', '-ac', '2', "#{out}/Audio/BGM/tone.ogg"]
ff['-i', "#{out}/Audio/BGM/tone.wav", '-c:a', 'libmp3lame', "#{out}/Audio/ME/jingle.mp3"]
FileUtils.mv("#{out}/Audio/BGM/tone.wav", "#{out}/Audio/BGM/wave.wav")
ff['-f', 'lavfi', '-i', 'testsrc=size=64x48:rate=10:duration=1', "#{out}/Graphics/Pictures/anim.gif"]
ff['-f', 'lavfi', '-i', 'testsrc=size=64x48', '-frames:v', '1', "#{out}/Graphics/Pictures/photo.jpg"]
ff['-f', 'lavfi', '-i', 'testsrc=size=320x240:rate=10:duration=3', "#{out}/Graphics/Pictures/long.gif"]
# Optional: any .sf2, for the MIDI check
FileUtils.cp(ARGV[1], "#{out}/soundfont.sf2") if ARGV[1]

main = File.read(File.join(__dir__, 'main.rb'))
File.binwrite("#{out}/Data/Scripts.rxdata", Marshal.dump([[1, 'Main', Zlib::Deflate.deflate(main)]]))
File.write("#{out}/Game.ini", "[Game]\r\nLibrary=RGSS104E.dll\r\nScripts=Data\\Scripts.rxdata\r\nTitle=Vita smoke test\r\n")
# With a BOM, like files saved on Windows
font = ARGV[1] ? %(  "midiSoundFont": "soundfont.sf2",\n) : ''
File.write("#{out}/mkxp.json", %(\uFEFF{\n  // comment\n  "rgssVersion": 1,\n  "defScreenW": 512,\n  "defScreenH": 384,\n  "vsync": true,\n#{font}}\n))
