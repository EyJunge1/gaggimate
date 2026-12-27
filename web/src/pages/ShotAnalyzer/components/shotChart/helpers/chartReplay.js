export const replayRevealPlugin = {
  id: 'replayReveal',
  beforeDatasetsDraw(chart) {
    if (!chart?.$replayRevealEnabled || !chart.chartArea || !chart.scales?.x) return;
    const cutoffX = Number(chart.$replayRevealX);
    if (!Number.isFinite(cutoffX)) return;

    const cutoffPixelRaw = chart.scales.x.getPixelForValue(cutoffX);
    const cutoffPixel = Math.min(
      chart.chartArea.right,
      Math.max(
        chart.chartArea.left,
        Number.isFinite(cutoffPixelRaw) ? cutoffPixelRaw : chart.chartArea.left,
      ),
    );
    const clipWidth = Math.max(0, cutoffPixel - chart.chartArea.left);

    // Clip only the plotted area so axes, ticks, and annotations can still be
    // controlled independently while the data itself is progressively revealed.
    chart.ctx.save();
    chart.ctx.beginPath();
    chart.ctx.rect(
      chart.chartArea.left,
      chart.chartArea.top,
      clipWidth,
      chart.chartArea.bottom - chart.chartArea.top,
    );
    chart.ctx.clip();
    chart.$replayRevealClipActive = true;
  },
  afterDatasetsDraw(chart) {
    if (!chart?.$replayRevealClipActive) return;
    chart.ctx.restore();
    chart.$replayRevealClipActive = false;
  },
};

function clampReplayIndex(value, maxIndex) {
  if (!Number.isFinite(value)) return 0;
  return Math.max(0, Math.min(maxIndex, value));
}

function getReplayFrameIndex(xValue, shotStartSec, durationSec, frameCount) {
  if (frameCount <= 0 || durationSec <= 0) return 0;
  // Replay annotations are mapped onto the same normalized frame timeline as the
  // dataset samples so both appear in lockstep during playback/export.
  const progress = (xValue - shotStartSec) / durationSec;
  return clampReplayIndex(Math.floor(progress * frameCount), frameCount);
}

function pushReplayPoint(points, point) {
  if (!point || !Number.isFinite(point.x) || !Number.isFinite(point.y)) return;
  const lastPoint = points[points.length - 1];
  if (lastPoint && lastPoint.x === point.x && lastPoint.y === point.y) return;
  points.push(point);
}

function getReplayDatasetStrategy(label) {
  switch (label) {
    case 'Pressure':
    case 'Pump Flow':
    case 'Puck Flow':
    case 'Weight Flow':
      return 'extrema';
    default:
      return 'carry';
  }
}

function buildReplayDatasetMeta({ data, label }) {
  const fullData = Array.isArray(data)
    ? data.filter(p => Number.isFinite(p?.x) && Number.isFinite(p.y))
    : [];
  return {
    fullData,
    activeData: [],
    cursor: 0,
    boundary: false,
    extrema: getReplayDatasetStrategy(label) === 'extrema',
  };
}

export function advanceReplayDataset(meta, time, reset = false) {
  const { activeData, fullData } = meta;
  if (reset) {
    activeData.length = 0;
    meta.cursor = 0;
  } else if (meta.boundary) activeData.pop();
  meta.boundary = false;
  // Consume only occupied intervals, retaining extrema even when playback skips frames.
  while (meta.cursor < fullData.length && fullData[meta.cursor].x <= time) {
    const first = meta.cursor++;
    if (!meta.extrema) {
      pushReplayPoint(activeData, fullData[first]);
      continue;
    }
    let min = first,
      max = first;
    const bucket = meta.bucket(fullData[first]);
    while (
      meta.cursor < fullData.length &&
      fullData[meta.cursor].x <= time &&
      meta.bucket(fullData[meta.cursor]) === bucket
    ) {
      const i = meta.cursor++;
      if (fullData[i].y < fullData[min].y) min = i;
      if (fullData[i].y > fullData[max].y) max = i;
    }
    pushReplayPoint(activeData, fullData[first]);
    pushReplayPoint(activeData, fullData[Math.min(min, max)]);
    pushReplayPoint(activeData, fullData[Math.max(min, max)]);
    pushReplayPoint(activeData, fullData[meta.cursor - 1]);
  }
  const left = fullData[meta.cursor - 1],
    right = fullData[meta.cursor];
  if (left && right && left.x < time && time < right.x) {
    pushReplayPoint(activeData, {
      x: time,
      y: left.y + (right.y - left.y) * ((time - left.x) / (right.x - left.x)),
    });
    meta.boundary = true;
  }
  return activeData;
}

function buildReplayAnnotationMeta(annotations, shotStartSec, maxTime, frameCount) {
  const durationSec = Math.max(0, maxTime - shotStartSec);
  return Object.entries(annotations || {}).reduce((acc, [key, annotation]) => {
    const time = Number(annotation?.value);
    if (!Number.isFinite(time)) return acc;

    acc.push({
      key,
      time,
      baseDisplay: annotation?.display !== false,
      frameIndex: getReplayFrameIndex(time, shotStartSec, durationSec, frameCount),
    });
    return acc;
  }, []);
}

export function buildShotChartReplayModel({
  mainDatasets,
  tempDatasets,
  mainAnnotations,
  tempAnnotations,
  shotStartSec,
  maxTime,
  frameDurationSec,
}) {
  const durationSec = Math.max(0, maxTime - shotStartSec);
  const frameCount = Math.max(1, Math.ceil(durationSec / Math.max(frameDurationSec, 0.001)));

  // Build one replay runtime description that can be shared by both live replay
  // and export. The caller stays responsible only for applying frames over time.
  return {
    frameCount,
    totalDurationSec: durationSec,
    prepareDatasets() {
      if (this.mainReplayDatasets) return;
      const bucket = p => Math.max(0, Math.ceil((p.x - shotStartSec) / frameDurationSec));
      const prepare = dataset => ({ ...buildReplayDatasetMeta(dataset), bucket });
      this.mainReplayDatasets = (mainDatasets || []).map(prepare);
      this.tempReplayDatasets = (tempDatasets || []).map(prepare);
    },
    mainAnnotationMeta: buildReplayAnnotationMeta(
      mainAnnotations,
      shotStartSec,
      maxTime,
      frameCount,
    ),
    tempAnnotationMeta: buildReplayAnnotationMeta(
      tempAnnotations,
      shotStartSec,
      maxTime,
      frameCount,
    ),
  };
}
