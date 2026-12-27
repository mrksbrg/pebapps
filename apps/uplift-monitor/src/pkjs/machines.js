// Finds the latest work of each machine in the campaign's public repository on GitHub.
// Uses the pages for git and feed readers, because the API allows few requests without a login.
var REPO_URL = 'https://github.com/mrksbrg/gta3-decomp';
// Written by whoever runs the campaign, see README.md. Without it no machine is blocked.
var STATUS_URL = 'https://raw.githubusercontent.com/mrksbrg/gta3-decomp/campaign/status/status.json';
var MACHINES = [
  { name: 'Laptop 1', lane: 'lap1' },
  { name: 'Laptop 2', lane: 'lap2' },
  { name: 'MacBook', lane: 'mac' },
  // The desktop tests for the others. It works on one shared branch and seldom refactors.
  { name: 'Desktop', lane: 'win', branch: 'campaign/win-01' }
];
var MAX_DETAIL = 38; // the watch can save 255 bytes for all machines together
var TIMEOUT_MS = 20000;

function getText(url, callback) {
  var xhr = new XMLHttpRequest();
  var done = false;
  function finish(text) {
    if (!done) {
      done = true;
      clearTimeout(timer);
      callback(text);
    }
  }
  var timer = setTimeout(function() {
    finish(null);
    xhr.abort();
  }, TIMEOUT_MS);
  xhr.onload = function() {
    finish(xhr.status === 200 ? xhr.responseText : null);
  };
  xhr.onerror = function() {
    finish(null);
  };
  xhr.open('GET', url);
  xhr.send();
}

// A lane numbers its branches, campaign/mac-05, and works on the highest.
function currentBranch(refs, lane) {
  var pattern = new RegExp('refs/heads/campaign/' + lane + '-(\\d+)$', 'gm');
  var best = null;
  var match;
  while ((match = pattern.exec(refs))) {
    if (!best || Number(match[1]) > Number(best)) {
      best = match[1];
    }
  }
  return best && 'campaign/' + lane + '-' + best;
}

function unescapeHtml(text) {
  return text.replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'").replace(/&amp;/g, '&');
}

// The commits of a feed, newest first, as { time, message }.
function parseFeed(feed) {
  return feed.split('<entry>').slice(1).map(function(entry) {
    var content = /<content[^>]*>([\s\S]*?)<\/content>/.exec(entry);
    var updated = /<updated>([^<]*)</.exec(entry);
    if (!content || !updated) {
      return null;
    }
    // The message is escaped as HTML, and that HTML is escaped again for the feed.
    var message = unescapeHtml(unescapeHtml(content[1]).replace(/<[^>]*>/g, '')).trim();
    return { time: Math.floor(Date.parse(updated[1]) / 1000), message: message };
  }).filter(function(commit) {
    return commit && !/^Merge /.test(commit.message);
  });
}

// "ScriptDebug 4.90 > 4.99" for a refactoring step, else the first line of the message.
function describe(message) {
  var step = /^refactor\(([^)]*)\): (split )?/.exec(message);
  if (!step) {
    return message.split('\n')[0];
  }
  var health = /^Code-Health: \S+ ([\d.]+) -> ([\d.]+)/m.exec(message);
  return (step[2] ? 'Split ' : '') + step[1] +
    (health && !step[2] ? ' ' + health[1] + ' > ' + health[2] : '');
}

// Calls back with the blocked machines as { lane: { since, what } }.
function getBlocked(callback) {
  getText(STATUS_URL, function(text) {
    var blocked = {};
    try {
      JSON.parse(text || '{}').blocked.forEach(function(block) {
        blocked[block.lane] = { since: Number(block.since) || 0, what: String(block.what) };
      });
    } catch (e) {
      console.log('No status of the machines');
    }
    callback(blocked);
  });
}

// The numbers of the pull requests that can be merged, oldest first. GitHub has a "merge" ref
// only for those that are open and have no conflicts.
function readyToMerge(refs) {
  return (refs.match(/refs\/pull\/\d+\/merge/g) || []).map(function(ref) {
    return Number(ref.split('/')[2]);
  }).sort(function(a, b) {
    return a - b;
  });
}

// Calls back with:
// - blockedSince: the time of the newest block, 0 if there is none
// - ready: the numbers of the pull requests to merge, or null if GitHub fails
// - lines: one line per machine, or null if GitHub fails: time, space, name, tab, detail.
//   A detail that starts with "!" says why the machine is blocked.
module.exports = function getMachines(callback) {
  getBlocked(function(blocked) {
    var result = {
      blockedSince: Object.keys(blocked).reduce(function(max, lane) {
        return Math.max(max, blocked[lane].since);
      }, 0),
      ready: null,
      lines: null
    };
    getText(REPO_URL + '.git/info/refs?service=git-upload-pack', function(refs) {
      if (!refs) {
        callback(result);
        return;
      }
      result.ready = readyToMerge(refs);
      getLines(refs, blocked, function(lines) {
        result.lines = lines;
        callback(result);
      });
    });
  });
};

function getLines(refs, blocked, callback) {
  var lines = [];
  var left = MACHINES.length;
  MACHINES.forEach(function(machine, i) {
    var branch = machine.branch || currentBranch(refs, machine.lane);
    getText(REPO_URL + '/commits/' + branch + '.atom', function(feed) {
      var commits = feed ? parseFeed(feed) : [];
      var steps = commits.filter(function(commit) {
        return /^refactor\(/.test(commit.message);
      });
      var latest = !machine.branch && steps[0] || commits[0];
      if (latest) {
        var block = blocked[machine.lane];
        var detail = (block ? '!' + block.what : describe(latest.message)).replace(/[^\x20-\x7e]/g, ' ');
        lines[i] = latest.time + ' ' + machine.name + '\t' + detail.slice(0, MAX_DETAIL);
      }
      if (--left === 0) {
        // One missing machine would look like a machine that is gone, so all or nothing.
        callback(lines.filter(Boolean).length === MACHINES.length ? lines.join('\n') : null);
      }
    });
  });
}
