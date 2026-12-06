# Writes the web page into the build folder (cmake -DSRC=<web folder> -DOUT=<build web folder>
# -P page.cmake). The page asks for each file with a hash of its contents in the address
# (app.js?v=...), so a browser fetches a new build instead of using an old one from its cache, and
# the service worker (sw.js) keeps exactly these files for offline use.
cmake_minimum_required(VERSION 3.16)
function(hash_of path out)
    file(MD5 "${path}" h)
    string(SUBSTRING "${h}" 0 12 h)
    set(${out} "${h}" PARENT_SCOPE)
endfunction()

hash_of("${SRC}/app.js" app)
hash_of("${SRC}/samples.js" samples)
hash_of("${SRC}/worker.js" worker)
hash_of("${OUT}/ct_web.js" js)
hash_of("${OUT}/ct_web.wasm" wasm)

file(READ "${SRC}/index.html" page)
string(REPLACE "src=\"app.js\"" "src=\"app.js?v=${app}\"" page "${page}")
string(REPLACE "src=\"samples.js\"" "src=\"samples.js?v=${samples}\"" page "${page}")
string(REPLACE "<meta name=\"ct-js\" content=\"\">" "<meta name=\"ct-js\" content=\"${js}\">" page "${page}")
string(REPLACE "<meta name=\"ct-wasm\" content=\"\">" "<meta name=\"ct-wasm\" content=\"${wasm}\">" page "${page}")
string(REPLACE "<meta name=\"ct-worker\" content=\"\">" "<meta name=\"ct-worker\" content=\"${worker}\">" page "${page}")
file(WRITE "${OUT}/index.html" "${page}")

foreach(name app.js samples.js worker.js manifest.webmanifest icon.svg icon-192.png icon-512.png)
    configure_file("${SRC}/${name}" "${OUT}/${name}" COPYONLY)
endforeach()

# The files to keep offline, as the page and worker ask for them
set(FILES "\"./\", \"app.js?v=${app}\", \"samples.js?v=${samples}\", \"worker.js?v=${worker}&js=${js}&wasm=${wasm}\", \"ct_web.js?v=${js}\", \"ct_web.wasm?v=${wasm}\", \"manifest.webmanifest\", \"icon.svg\", \"icon-192.png\", \"icon-512.png\"")
string(MD5 VERSION "${page}${app}${samples}${worker}${js}${wasm}")
string(SUBSTRING "${VERSION}" 0 12 VERSION)
file(READ "${SRC}/sw.js" sw)
string(REPLACE "@VERSION@" "${VERSION}" sw "${sw}")
string(REPLACE "@FILES@" "${FILES}" sw "${sw}")
file(WRITE "${OUT}/sw.js" "${sw}")
