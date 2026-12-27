export async function recordStream(stream, Recorder, mimeType, renderFrames, signal, defaultError) {
  let recorder;
  const frames = new AbortController();
  const chunks = [];
  let error;
  let finish;
  // Never reject from an event while the render loop is still awaiting its timer.
  const stopped = new Promise(resolve => {
    finish = resolve;
  });
  const abort = () => {
    frames.abort();
    finish();
  };
  const fail = event => {
    error = event.error || defaultError();
    abort();
  };
  const collect = event => {
    if (event.data?.size) chunks.push(event.data);
  };
  try {
    recorder = new Recorder(stream, {
      ...(mimeType ? { mimeType } : {}),
      videoBitsPerSecond: 10_000_000,
    });
    recorder.addEventListener('dataavailable', collect);
    recorder.addEventListener('error', fail);
    recorder.addEventListener('stop', finish);
    signal?.addEventListener('abort', abort);
    if (signal?.aborted) abort();
    if (!frames.signal.aborted) {
      recorder.start();
      await renderFrames(frames.signal);
      if (recorder.state !== 'inactive') recorder.stop();
      await stopped;
    }
    if (error) throw error;
    if (signal?.aborted) throw new DOMException('Replay export aborted.', 'AbortError');
    return new Blob(chunks, { type: recorder.mimeType || mimeType || 'video/webm' });
  } catch (cause) {
    throw error || cause;
  } finally {
    signal?.removeEventListener('abort', abort);
    recorder?.removeEventListener('dataavailable', collect);
    recorder?.removeEventListener('error', fail);
    recorder?.removeEventListener('stop', finish);
    try {
      if (recorder && recorder.state !== 'inactive') recorder.stop();
    } catch {
      /* already stopping */
    }
    stream.getTracks().forEach(track => track.stop());
  }
}
