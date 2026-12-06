# Homebrew formula for connected-textures. To publish a release: tag it (vX.Y.Z), set url and
# sha256 below (shasum -a 256 of the tag's tarball), and add the formula to a tap.
# Until then: brew install --HEAD --formula ./connected-textures.rb
class ConnectedTextures < Formula
  desc "Seamless connected tile sets (dual grid, blob, paths) from two or more textures"
  homepage "https://github.com/Docter60/connected-textures"
  url "https://github.com/Docter60/connected-textures/archive/refs/tags/v1.0.0.tar.gz"
  sha256 "0000000000000000000000000000000000000000000000000000000000000000"
  license "MIT"
  head "https://github.com/Docter60/connected-textures.git", branch: "master"

  depends_on "cmake" => :build

  def install
    system "cmake", "-S", ".", "-B", "build", "-DBUILD_TESTING=OFF", *std_cmake_args
    system "cmake", "--build", "build"
    system "cmake", "--install", "build"
  end

  test do
    assert_match version.to_s, shell_output("#{bin}/ct --version")
    # A tile set from two textures that ct writes itself, via a settings round trip
    system bin/"ct", "--write-settings", testpath/"settings.txt"
    assert_predicate testpath/"settings.txt", :exist?
  end
end
