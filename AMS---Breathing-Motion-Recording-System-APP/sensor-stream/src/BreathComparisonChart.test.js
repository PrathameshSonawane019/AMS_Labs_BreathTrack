import { render, screen } from "@testing-library/react";
import BreathComparisonChart from "./BreathComparisonChart";

// jsdom has no layout engine. Give the real Recharts plot a viewport.
jest.mock("recharts", () => ({
  ...jest.requireActual("recharts"),
  ResponsiveContainer: ({ children }) => require("react").cloneElement(children, { width: 720, height: 275 }),
}));

test("renders motion and litres on separate axes and breaks only the missing line", () => {
  const rows = [
    { offsetMs: -400, motion: -1, volumeL: 12.4 },
    { offsetMs: -300, motion: 0, volumeL: 12.6 },
    { offsetMs: -200, motion: 1, volumeL: null },
    { offsetMs: -100, motion: 0, volumeL: 12.3 },
    { offsetMs: 0, motion: -1, volumeL: 12.1 },
  ];
  const { container } = render(<BreathComparisonChart rows={rows} hasVolume />);
  expect(screen.getByText("Relative motion")).toBeInTheDocument();
  expect(screen.getByText("Volume (L)")).toBeInTheDocument();
  const paths = [...container.querySelectorAll("path.recharts-line-curve")].map(p => p.getAttribute("d"));
  expect(paths).toHaveLength(2);
  expect(paths.map(d => d.match(/M/g).length)).toEqual([1, 2]);
  expect(paths.join("")).not.toMatch(/NaN|Infinity/);
});
