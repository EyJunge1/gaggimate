export function observeChartResize(view, resize) {
  const viewport = view.visualViewport;
  let frame = null,
    timer;
  const schedule = () => {
    if (frame !== null) return;
    frame = view.requestAnimationFrame(() => {
      frame = null;
      resize();
    });
  };
  const orient = () => {
    view.clearTimeout(timer);
    timer = view.setTimeout(schedule, 100);
  };
  view.addEventListener('resize', schedule);
  viewport?.addEventListener('resize', schedule);
  view.addEventListener('orientationchange', orient);
  schedule();
  return () => {
    view.removeEventListener('resize', schedule);
    viewport?.removeEventListener('resize', schedule);
    view.removeEventListener('orientationchange', orient);
    view.clearTimeout(timer);
    if (frame !== null) view.cancelAnimationFrame(frame);
  };
}
