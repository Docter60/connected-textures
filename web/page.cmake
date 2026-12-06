# Writes the web page into the build folder (cmake -DSRC=<web folder> -DOUT=<build web folder>
# -P page.cmake). The page asks for each file with a hash of its contents in the address
# (app.js?v=...), so a browser fetches a new build instead of using an old one from its cache.
file(MD5 "${SRC}/app.js" app)
file(MD5 "${OUT}/ct_web.js" js)
file(MD5 "${OUT}/ct_web.wasm" wasm)
string(SUBSTRING "${app}" 0 12 app)
string(SUBSTRING "${js}" 0 12 js)
string(SUBSTRING "${wasm}" 0 12 wasm)
file(READ "${SRC}/index.html" page)
string(REPLACE "src=\"ct_web.js\"" "src=\"ct_web.js?v=${js}\"" page "${page}")
string(REPLACE "src=\"app.js\"" "src=\"app.js?v=${app}\"" page "${page}")
string(REPLACE "<meta name=\"ct-wasm\" content=\"\">" "<meta name=\"ct-wasm\" content=\"${wasm}\">" page "${page}")
file(WRITE "${OUT}/index.html" "${page}")
configure_file("${SRC}/app.js" "${OUT}/app.js" COPYONLY)
