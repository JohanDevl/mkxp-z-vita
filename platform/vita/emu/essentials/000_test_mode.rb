# Placed in Data/Scripts by run-essentials: compiles the PBS files on the first
# start (a released game ships the result), then behaves like a released game.
$DEBUG = !File.exist?("Data/species.dat")
System.puts("ESS debug=#{$DEBUG}")
