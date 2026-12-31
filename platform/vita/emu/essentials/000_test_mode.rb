# Placed in Data/Scripts by run-essentials: compiles the PBS files on the first
# start (a released game ships the result), then behaves like a released game.
$DEBUG = !File.exist?("Data/species.dat")
System.puts("ESS debug=#{$DEBUG}")

# L held + R logs the graphics objects that are alive, to look for leaks.
module Input
  class << self
    alias ess_update update
    def update
      ess_update
      ess_log_graphics if press?(Input::L) && trigger?(Input::R)
    end

    def ess_log_graphics
      GC.start
      sizes = Hash.new(0)
      ObjectSpace.each_object(Bitmap) { |b| sizes[[b.width, b.height]] += 1 unless b.disposed? }
      total = sizes.sum { |(w, h), n| w * h * 4 * n } / 1024
      top = sizes.sort_by { |(w, h), n| -w * h * n }.first(8).map { |(w, h), n| "#{n} x #{w}x#{h}" }
      others = [Sprite, Window, Viewport, Plane, Tilemap].map { |c| "#{c} #{ObjectSpace.each_object(c).count { |o| !o.disposed? }}" }
      System.puts("ESS bitmaps #{sizes.values.sum} (#{total} KiB): #{top.join(', ')} | #{others.join(', ')}")
    end
  end
end
