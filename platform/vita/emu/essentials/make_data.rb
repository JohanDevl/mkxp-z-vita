#!/usr/bin/env ruby
# Writes the RPG Maker data files (maps, tilesets, system, ...) that the public
# Pokemon Essentials repository leaves out, with synthetic content, so that its
# scripts can run. Usage: make_data.rb <essentials checkout copy>
require 'fileutils'
root = ARGV[0] or abort 'usage: make_data.rb <project dir>'
engine = File.expand_path('../../../..', __dir__)

class Table
  attr_reader :xsize, :ysize, :zsize
  def initialize(x, y = 1, z = 1)
    @dim = z > 1 ? 3 : (y > 1 ? 2 : 1)
    @xsize, @ysize, @zsize = x, y, z
    @d = Array.new(x * y * z, 0)
  end
  def [](x, y = 0, z = 0) = @d[x + y * @xsize + z * @xsize * @ysize]
  def []=(*a)
    v = a.pop
    x, y, z = a[0], a[1] || 0, a[2] || 0
    @d[x + y * @xsize + z * @xsize * @ysize] = v
  end
  def _dump(_) = [@dim, @xsize, @ysize, @zsize, @d.size].pack('l<5') + @d.pack('s<*')
end
Quad = Class.new { def initialize(*a) = @a = (a + [255.0] * 4).first(4); def _dump(_) = @a.map(&:to_f).pack('E4') }
Color = Class.new(Quad)
Tone = Class.new(Quad)

# The RPG::* data classes, from the engine's own RGSS1 module
hex = File.read("#{engine}/binding/module_rpg1.rb.xxd").scan(/0x(\h\h)/).flatten
rpg = [hex.join].pack('H*').force_encoding('UTF-8').lines
first = rpg.index { |l| l =~ /^  class Map$/ }
last = rpg.rindex { |l| l =~ /^end/ }
eval("module RPG\n#{rpg[first...last].join}\nend")

save = ->(name, obj) { File.binwrite("#{root}/Data/#{name}.rxdata", Marshal.dump(obj)) }
cmd = ->(code, *params) { RPG::EventCommand.new(code, 0, params) }
script = ->(text) { text.lines(chomp: true).each_with_index.map { |l, i| cmd[i.zero? ? 355 : 655, l] } }

event = lambda do |id, name, x, y, char: '', trigger: 0, list: [], once: false|
  ev = RPG::Event.new(x, y)
  ev.id = id
  ev.name = name
  page = ev.pages[0]
  page.graphic.character_name = char
  page.trigger = trigger
  page.list = list + (once ? [cmd[123, 'A', 0]] : []) + [cmd[0]]
  if once
    done = RPG::Event::Page.new
    done.condition.self_switch_valid = true
    done.condition.self_switch_ch = 'A'
    ev.pages << done
  end
  ev
end

# Tile ids: 384.. are the tileset's, 48*n the autotiles
GROUND, PATH, TREE, GRASS, WATER = 384, 385, 386, 387, 48
tileset = RPG::Tileset.new
tileset.id = 1
tileset.name = 'Outside'
tileset.tileset_name = 'Outside'
tileset.autotile_names = ['Sea', 'Flowers1', '', '', '', '', '']
size = 384 + 8 * 500
tileset.passages = Table.new(size)
tileset.priorities = Table.new(size)
tileset.terrain_tags = Table.new(size)
tileset.passages[TREE] = 15
tileset.priorities[0] = 5
tileset.terrain_tags[GRASS] = 2
(48..95).each { |t| tileset.passages[t] = 0; tileset.terrain_tags[t] = 7 }
save['Tilesets', [nil, tileset] + (2..30).map { |i| t = Marshal.load(Marshal.dump(i)); s = RPG::Tileset.new; s.id = t; s.name = "Unused #{t}"; s.tileset_name = 'Outside'; s.autotile_names = [''] * 7; s.passages = s.priorities = s.terrain_tags = Table.new(size); s }]

names = File.read("#{root}/PBS/map_metadata.txt", encoding: 'BOM|UTF-8').scan(/^\[(\d+)\][^\n]*\n(?:#[^\n]*\n)*Name = ([^\r\n]*)/)
infos = {}
names.each_with_index do |(id, name), order|
  id = id.to_i
  info = RPG::MapInfo.new
  info.name = name
  info.order = order + 1
  infos[id] = info
  map = RPG::Map.new(100, 80)
  map.autoplay_bgm = true
  map.bgm = RPG::AudioFile.new('Field', 80, 100)
  100.times do |x|
    80.times do |y|
      border = x < 1 || y < 1 || x > 98 || y > 78
      map.data[x, y, 0] = GROUND
      map.data[x, y, 0] = PATH if (y - 15).abs < 2 || (x - 20).abs < 2
      map.data[x, y, 1] = GRASS if (30..45).cover?(x) && (18..30).cover?(y)
      map.data[x, y, 0] = WATER if (50..60).cover?(x) && (5..12).cover?(y)
      map.data[x, y, 2] = TREE if border || ((x * 7 + y * 13) % 53).zero? && (y - 15).abs > 2 && (x - 20).abs > 2 && !(30..45).cover?(x)
    end
  end
  if id == 2
    map.events[1] = event[1, 'Start', 0, 0, trigger: 3, once: true, list: script[<<~'RUBY']]
      pbChangePlayer(1)
      $player.name = "Vita"
      pbAddToPartySilent(:PIKACHU, 30)
      pbAddToPartySilent(:BULBASAUR, 28)
      $player.has_pokedex = true
      $player.has_pokegear = true
      $player.has_running_shoes = true
      $bag.add(:POTION, 5)
      $bag.add(:POKEBALL, 10)
      System.puts("ESS player ready")
    RUBY
    map.events[2] = event[2, 'Talker', 20, 12, char: 'NPC 01', list: [cmd[101, 'Bonjour ! Ceci est un long texte accentué :'], cmd[401, 'été, garçon, Pokémon, œuf.']]]
    map.events[3] = event[3, 'Wild', 22, 14, char: 'NPC 02', list: script["WildBattle.start(:RATTATA, 5)\nSystem.puts(\"ESS wild battle over\")\n$player.heal_party\n$game_player.turn_down"]]
    map.events[4] = event[4, 'Trainer', 24, 14, char: 'NPC 03', list: script["TrainerBattle.start(:CAMPER, \"Liam\")\nSystem.puts(\"ESS trainer battle over\")\n$player.heal_party\n$game_player.turn_down"]]
    map.events[5] = event[5, 'Door', 20, 20, char: '', trigger: 1, list: [cmd[201, 0, 3, 8, 10, 0, 0]]]
    12.times { |i| e = event[10 + i, "Walker#{i}", 8 + i, 10 + i % 7, char: 'NPC 01']; e.pages[0].move_type = 1; map.events[10 + i] = e }
  end
  save[format('Map%03d', id), map]
end
save['MapInfos', infos]

sys = RPG::System.new
sys.magic_number = 1
sys.start_map_id = 2
sys.start_x = 20
sys.start_y = 15
sys.switches = [nil] + Array.new(200) { |i| "Switch #{i + 1}" }
sys.variables = [nil] + Array.new(200) { |i| "Variable #{i + 1}" }
sys.windowskin_name = 'choice 1'
sys.title_bgm = RPG::AudioFile.new('Title', 90, 100)
sys.cursor_se = RPG::AudioFile.new('GUI sel cursor', 80)
sys.decision_se = RPG::AudioFile.new('GUI sel decision', 80)
sys.cancel_se = RPG::AudioFile.new('GUI sel cancel', 80)
sys.buzzer_se = RPG::AudioFile.new('GUI sel buzzer', 80)
save['System', sys]
save['CommonEvents', [nil] + (1..20).map { |i| c = RPG::CommonEvent.new; c.id = i; c }]
save['Animations', [nil] + (1..20).map { |i| a = RPG::Animation.new; a.id = i; a }]
File.write("#{root}/Game.ini", "[Game]\r\nScripts=Data\\Scripts.rxdata\r\nTitle=Essentials test\r\n")
puts "#{infos.size} maps"
