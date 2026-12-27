// Works out from CodeScene's file scores how much of the game code has reached the goal,
// and passes it to the watch.
var settingsUrl = require('./settings');

var FILES_URL = 'https://api.codescene.io/v2/projects/87738/analyses/latest/files'; // _GTA3-uplift
var GAME_CODE = 'gta3-decomp/src/';
var GOAL = 10;
var PAGE_SIZE = 200; // the most CodeScene gives at once
var TOKEN_KEY = 'codescene-token';
var TIMEOUT_MS = 20000; // per page

var refreshing = false;

function send(message) {
  Pebble.sendAppMessage(message, null, function() {
    console.log('The watch did not take the message');
  });
}

// Calls back with an error text for the watch, or with null and the page.
function getPage(token, number, callback) {
  var xhr = new XMLHttpRequest();
  var done = false;
  function finish(error, page) {
    if (!done) {
      done = true;
      clearTimeout(timer);
      callback(error, page);
    }
  }
  var timer = setTimeout(function() {
    finish('CodeScene not reached');
    xhr.abort();
  }, TIMEOUT_MS);

  xhr.onload = function() {
    if (xhr.status === 401 || xhr.status === 403) {
      finish('Token not accepted');
      return;
    }
    if (xhr.status !== 200) {
      finish('CodeScene error ' + xhr.status);
      return;
    }
    var page;
    try {
      page = JSON.parse(xhr.responseText);
    } catch (e) {
      finish('Unexpected answer');
      return;
    }
    finish(null, page);
  };
  xhr.onerror = function() {
    finish('CodeScene not reached');
  };
  xhr.open('GET', FILES_URL + '?page_size=' + PAGE_SIZE + '&page=' + number);
  xhr.setRequestHeader('Authorization', 'Bearer ' + token);
  xhr.setRequestHeader('Accept', 'application/json');
  xhr.send();
}

function newTotals() {
  return { files: 0, filesDone: 0, lines: 0, linesDone: 0, weightedScore: 0 };
}

function addFiles(totals, files) {
  files.forEach(function(file) {
    var score = file.code_health.current_score; // "-" for files without a score
    if (typeof score !== 'number' || file.path.indexOf(GAME_CODE) !== 0) {
      return;
    }
    totals.files++;
    totals.lines += file.lines_of_code;
    totals.weightedScore += score * file.lines_of_code;
    if (score >= GOAL) {
      totals.filesDone++;
      totals.linesDone += file.lines_of_code;
    }
  });
}

function toMessage(totals) {
  if (!totals.lines) {
    return { ERROR: 'No game code found' };
  }
  return {
    FILES_DONE: totals.filesDone,
    FILES_TOTAL: totals.files,
    // Rounded down, so that 100% means finished.
    LINES_DONE_PERCENT: Math.floor(100 * totals.linesDone / totals.lines),
    AVERAGE: Math.round(100 * totals.weightedScore / totals.lines),
    FETCHED_AT: Math.floor(Date.now() / 1000)
  };
}

function refresh() {
  if (refreshing) {
    return;
  }
  var token = localStorage.getItem(TOKEN_KEY);
  if (!token) {
    send({ ERROR: 'Add token in phone app' });
    return;
  }
  var totals = newTotals();
  refreshing = true;

  function finish(message) {
    refreshing = false;
    send(message);
  }

  function next(number) {
    getPage(token, number, function(error, page) {
      if (error) {
        finish({ ERROR: error });
        return;
      }
      var message;
      try {
        addFiles(totals, page.files);
        if (number < page.max_pages) {
          next(number + 1);
          return;
        }
        message = toMessage(totals);
      } catch (e) {
        console.log('Unexpected answer: ' + e);
        message = { ERROR: 'Unexpected answer' };
      }
      finish(message);
    });
  }
  next(1);
}

Pebble.addEventListener('ready', refresh);
Pebble.addEventListener('appmessage', refresh);

Pebble.addEventListener('showConfiguration', function() {
  Pebble.openURL(settingsUrl(Boolean(localStorage.getItem(TOKEN_KEY))));
});

Pebble.addEventListener('webviewclosed', function(event) {
  var settings;
  try {
    settings = JSON.parse(decodeURIComponent(event.response));
  } catch (e) {
    return; // closed without saving
  }
  if (typeof settings.token !== 'string') {
    return;
  }
  if (settings.token) {
    localStorage.setItem(TOKEN_KEY, settings.token);
  } else {
    localStorage.removeItem(TOKEN_KEY);
  }
  refresh();
});
