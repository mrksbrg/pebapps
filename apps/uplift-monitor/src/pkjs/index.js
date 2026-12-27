// Works out from CodeScene's file scores how far the game code has come toward the goal,
// now and in every analysis since the campaign began, and passes it to the watch.
var getMachines = require('./machines');
var settingsUrl = require('./settings');

var ANALYSES_URL = 'https://api.codescene.io/v2/projects/87738/analyses'; // _GTA3-uplift
var GAME_CODE = 'gta3-decomp/src/';
var CAMPAIGN_START = '2026-12-23';
var GOAL = 10;
// The campaign leaves these out: its own test harness, and files that no machine can compile.
var LEFT_OUT = ['extras/harness.cpp', 'core/Frontend_PS2.cpp', 'core/FrontendTriggers.h',
  'save/MemoryCard.cpp', 'core/skyfs.c', 'rw/TexturePools.cpp', 'rw/MemoryHeap.cpp',
  'rw/RwPS2AlphaTest.cpp', 'rw/RwMatFX.cpp'];
// These say that a file got worse lately. They are not smells in the code itself.
var NOT_SMELLS = ['Code Health Degradations', 'Complexity Trend Growth'];
// Names that are too long for the watch.
var SHORT_NAMES = {
  'Excess Number of Function Arguments': 'Too many arguments',
  'String Heavy Function Arguments': 'String arguments',
  'High Degree of Code Duplication': 'High duplication',
  'Duplicated Function Blocks': 'Duplicated blocks'
};
var TOP_SMELL_COUNT = 3;
var PAGE_SIZE = 200; // the most CodeScene gives at once
var LOWEST_COUNT = 5;
var MAX_TREND_POINTS = 40; // the watch has room for this many
var TREND_UNIT_S = 600;
var TOKEN_KEY = 'codescene-token';
var SAVED_KEY = 'analyses-2'; // raise the number when summarize() changes
var TIMEOUT_MS = 20000; // per request

var refreshing = false;

function send(message) {
  Pebble.sendAppMessage(message, null, function() {
    console.log('The watch did not take the message');
  });
}

// Calls back with an error text for the watch, or with null and the answer.
function getJson(token, url, callback) {
  var xhr = new XMLHttpRequest();
  var done = false;
  function finish(error, answer) {
    if (!done) {
      done = true;
      clearTimeout(timer);
      callback(error, answer);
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
    var answer;
    try {
      answer = JSON.parse(xhr.responseText);
    } catch (e) {
      finish('Unexpected answer');
      return;
    }
    finish(null, answer);
  };
  xhr.onerror = function() {
    finish('CodeScene not reached');
  };
  xhr.open('GET', url);
  xhr.setRequestHeader('Authorization', 'Bearer ' + token);
  xhr.setRequestHeader('Accept', 'application/json');
  xhr.send();
}

// Calls back with an error text, or with null and all files of an analysis.
function getFiles(token, analysisId, callback) {
  var files = [];
  function next(number) {
    var url = ANALYSES_URL + '/' + analysisId + '/files?page_size=' + PAGE_SIZE +
      '&page=' + number;
    getJson(token, url, function(error, page) {
      if (error) {
        callback(error);
        return;
      }
      files = files.concat(page.files);
      if (number < page.max_pages) {
        next(number + 1);
      } else {
        callback(null, files);
      }
    });
  }
  next(1);
}

// The game code that has a score. The score is "-" for files that have none.
function gameFiles(files) {
  return files.filter(function(file) {
    return typeof file.code_health.current_score === 'number' &&
      file.path.indexOf(GAME_CODE) === 0 &&
      LEFT_OUT.indexOf(file.path.slice(GAME_CODE.length)) < 0;
  });
}

function pathsAtGoal(files) {
  return gameFiles(files).filter(function(file) {
    return file.code_health.current_score >= GOAL;
  }).map(function(file) {
    return file.path;
  });
}

// The number of smells by type. CodeScene counts most types by place, and a few by file.
function countSmells(files) {
  var counts = {};
  files.forEach(function(file) {
    (file.code_health_rule_violations || []).forEach(function(violation) {
      var name = violation.code_smell;
      if (NOT_SMELLS.indexOf(name) < 0) {
        counts[name] = (counts[name] || 0) + (violation.count || 1);
      }
    });
  });
  return counts;
}

// The numbers the watch needs from one analysis. Small enough to keep on the phone.
// Files that were at the goal before the campaign are not counted, as on its dashboard.
function summarize(analysis, files, doneBefore) {
  var counted = gameFiles(files).filter(function(file) {
    return doneBefore.indexOf(file.path) < 0;
  });
  var scored = counted.map(function(file) {
    return { name: file.name, score: file.code_health.current_score, lines: file.lines_of_code };
  });
  if (!scored.length) {
    return null;
  }
  var lines = 0;
  var linesDone = 0;
  var weightedScore = 0;
  var groups = [0, 0, 0, 0]; // at the goal, 9 or more, 4 or more, below 4
  scored.forEach(function(file) {
    lines += file.lines;
    weightedScore += file.score * file.lines;
    if (file.score >= GOAL) {
      linesDone += file.lines;
    }
    groups[file.score >= GOAL ? 0 : file.score >= 9 ? 1 : file.score >= 4 ? 2 : 3]++;
  });
  scored.sort(function(a, b) {
    return a.score - b.score;
  });
  var smells = countSmells(counted);
  var smellNames = Object.keys(smells).sort(function(a, b) {
    return smells[b] - smells[a];
  });
  return {
    time: Math.floor(Date.parse(analysis.analysistime) / 1000),
    average: Math.round(100 * weightedScore / lines),
    // Rounded down, so that 100% means finished.
    percent: Math.floor(100 * linesDone / lines),
    groups: groups,
    smells: smellNames.reduce(function(sum, name) { return sum + smells[name]; }, 0),
    topSmells: smellNames.slice(0, TOP_SMELL_COUNT).map(function(name) {
      return smells[name] + ' ' + (SHORT_NAMES[name] || name).slice(0, 30);
    }).join('\n'),
    lowest: scored.slice(0, LOWEST_COUNT).filter(function(file) {
      return file.score < GOAL;
    }).map(function(file) {
      return file.score.toFixed(1) + ' ' + file.name.slice(0, 32);
    }).join('\n')
  };
}

function uint16s(numbers) {
  var bytes = [];
  numbers.forEach(function(number) {
    bytes.push(number & 255, (number >> 8) & 255);
  });
  return bytes;
}

function currentMessage(summary) {
  return {
    FILES_DONE: summary.groups[0],
    FILES_TOTAL: summary.groups.reduce(function(sum, count) { return sum + count; }, 0),
    LINES_DONE_PERCENT: summary.percent,
    AVERAGE: summary.average,
    ANALYZED_AT: summary.time,
    GROUPS_NOW: uint16s(summary.groups),
    SMELLS: summary.smells,
    TOP_SMELLS: summary.topSmells,
    LOWEST: summary.lowest
  };
}

// The trend as pairs: time since the start, average. The smells of the same analyses. Takes summaries from old to new.
function trendMessage(summaries) {
  var start = summaries[0].time;
  var count = Math.min(summaries.length, MAX_TREND_POINTS);
  var numbers = [];
  var smells = [];
  for (var i = 0; i < count; i++) {
    // Spreads the points evenly, and keeps the first and the last.
    var s = summaries[count < 2 ? 0 : Math.round(i * (summaries.length - 1) / (count - 1))];
    numbers.push(Math.floor((s.time - start) / TREND_UNIT_S), s.average);
    smells.push(s.smells);
  }
  return {
    TREND_START: start,
    TREND: uint16s(numbers),
    SMELL_TREND: uint16s(smells),
    GROUPS_START: uint16s(summaries[0].groups)
  };
}

// Finished analyses never change, so what comes from them is fetched only once.
function loadSaved() {
  try {
    return JSON.parse(localStorage.getItem(SAVED_KEY)) || { summaries: {} };
  } catch (e) {
    return { summaries: {} };
  }
}

function refreshMachines(callback) {
  getMachines(function(machines) {
    var message = { BLOCKED_SINCE: machines.blockedSince };
    // The watch keeps the old ones if GitHub fails, and shows when they were fetched.
    if (machines.lines) {
      message.MACHINES = machines.lines;
      message.MACHINES_AT = Math.floor(Date.now() / 1000);
    }
    if (machines.ready) {
      var ready = machines.ready;
      message.MERGE = ready.length > 2 ? ready.length + ' PRs' : ready.map(function(number) {
        return '#' + number;
      }).join(' ');
      message.MERGE_NEWEST = ready[ready.length - 1] || 0;
    }
    send(message);
    callback();
  });
}

function refreshHealth(callback) {
  if (refreshing) {
    callback();
    return;
  }
  var token = localStorage.getItem(TOKEN_KEY);
  if (!token) {
    send({ ERROR: 'Add token in phone app' });
    callback();
    return;
  }
  var saved = loadSaved();
  refreshing = true;

  function finish(error) {
    refreshing = false;
    if (error) {
      send({ ERROR: error });
    }
    callback();
  }

  function save() {
    localStorage.setItem(SAVED_KEY, JSON.stringify(saved));
  }

  function getDoneBefore(firstAnalysis, callback) {
    if (saved.doneBefore) {
      callback(null);
      return;
    }
    getFiles(token, firstAnalysis.id, function(error, files) {
      if (!error) {
        saved.doneBefore = pathsAtGoal(files);
        save();
      }
      callback(error);
    });
  }

  function getSummary(analysis, callback) {
    if (saved.summaries[analysis.id]) {
      callback(null, saved.summaries[analysis.id]);
      return;
    }
    getFiles(token, analysis.id, function(error, files) {
      var summary = error ? null : summarize(analysis, files, saved.doneBefore);
      if (!summary) {
        callback(error || 'No game code found');
        return;
      }
      saved.summaries[analysis.id] = summary;
      save();
      callback(null, summary);
    });
  }

  // Goes from the oldest analysis to the newest. The watch gets the trend at the end.
  function getTrend(analyses, summaries) {
    if (summaries.length === analyses.length) {
      send(trendMessage(summaries));
      finish();
      return;
    }
    getSummary(analyses[summaries.length], function(error, summary) {
      if (error) {
        finish('Trend not complete');
        return;
      }
      getTrend(analyses, summaries.concat(summary));
    });
  }

  getJson(token, ANALYSES_URL + '?page_size=100', function(error, answer) {
    if (error) {
      finish(error);
      return;
    }
    var analyses = answer.analyses.filter(function(analysis) {
      return analysis.analysistime >= CAMPAIGN_START;
    }).sort(function(a, b) {
      return a.analysistime < b.analysistime ? -1 : 1;
    });
    if (!analyses.length) {
      finish('No analysis found');
      return;
    }
    getDoneBefore(analyses[0], function(error) {
      if (error) {
        finish(error);
        return;
      }
      getSummary(analyses[analyses.length - 1], function(error, summary) {
        if (error) {
          finish(error);
          return;
        }
        send(currentMessage(summary));
        getTrend(analyses, []);
      });
    });
  });
}

function refresh() {
  var left = 2;
  function done() {
    if (--left === 0) {
      // Now the watch decides whether to buzz, and closes the app if it only opened to check.
      send({ CHECKED: 1 });
    }
  }
  refreshMachines(done);
  refreshHealth(done);
}

localStorage.removeItem('analyses-1'); // from an older version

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
