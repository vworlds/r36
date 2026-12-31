// saves/ in a browser (linked into every web build by r36.cmake, which puts the game's id here). The folder is kept in
// the browser's database (IndexedDB, one per game id, so games on the same site do not share it): loaded before the
// game starts, stored again after every change. When the browser gives no storage (some private windows) the game
// runs all the same, and its saves last until the page is closed.
Module['preRun'] = Module['preRun'] || [];
Module['preRun'].push(function () {
  var at = '/r36-saves/@R36_GAME_ID@';
  try {
    FS.mkdirTree(at);
    FS.mount(IDBFS, { autoPersist: true }, at);
    FS.symlink(at, '/saves');
  } catch (e) {
    console.warn('r36: saves will not be kept (' + e + ')');
    try { FS.mkdir('/saves'); } catch (e2) {}
    return;
  }
  addRunDependency('r36-saves');
  var done = false;
  var go = function (err) {
    if (done) return;
    done = true;
    if (err) console.warn('r36: saves will not be kept (' + err + ')');
    removeRunDependency('r36-saves');
  };
  setTimeout(function () { go('the browser did not answer'); }, 5000);
  try { FS.syncfs(true, go); } catch (e) { go(e); }
});
