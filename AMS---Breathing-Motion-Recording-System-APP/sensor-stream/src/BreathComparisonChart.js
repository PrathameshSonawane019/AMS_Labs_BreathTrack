import { CartesianGrid, Legend, Line, LineChart, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";
import { COMPARISON_WINDOW_MS } from "./breathComparison";

const motionColor = "#0b756f";
const volumeColor = "#ae4c20";

export default function BreathComparisonChart({ rows, hasVolume }) {
  return (
    <div className="chart-card">
      <h3>{hasVolume ? "IMU motion and spirometer volume" : "Relative breathing motion"} · last 30 seconds</h3>
      <ResponsiveContainer width="100%" height={275}>
        <LineChart data={rows} margin={{ top: 8, right: 8, bottom: 5, left: 0 }}>
          <CartesianGrid strokeDasharray="3 3" stroke="#e4edef" />
          <XAxis type="number" dataKey="offsetMs" domain={[-COMPARISON_WINDOW_MS, 0]}
            ticks={[-30000, -25000, -20000, -15000, -10000, -5000, 0]}
            tickFormatter={ms => ms === 0 ? "Latest" : `${ms / 1000}s`} tick={{ fontSize: 11 }} />
          <YAxis yAxisId="motion" domain={["auto", "auto"]} width={57} tick={{ fill: motionColor, fontSize: 11 }}
            label={{ value: "Relative motion", angle: -90, position: "insideLeft", fill: motionColor, fontSize: 11 }} />
          {hasVolume && <YAxis yAxisId="volume" orientation="right" domain={["auto", "auto"]} width={62}
            tick={{ fill: volumeColor, fontSize: 11 }}
            label={{ value: "Volume (L)", angle: 90, position: "insideRight", fill: volumeColor, fontSize: 11 }} />}
          <Tooltip labelFormatter={ms => `${(-ms / 1000).toFixed(1)} s before latest sample`}
            formatter={(value, name, item) => [
              item.dataKey === "volumeL" ? `${value.toFixed(3)} L` : `${value.toFixed(2)} rel.`, name
            ]} />
          <Legend />
          <Line yAxisId="motion" type="linear" dataKey="motion" name="Combined IMUs"
            stroke={motionColor} strokeWidth={2} dot={false} connectNulls={false} isAnimationActive={false} />
          {hasVolume && <Line yAxisId="volume" type="linear" dataKey="volumeL" name="Vernier signed volume"
            stroke={volumeColor} strokeWidth={2} strokeDasharray="6 3" dot={false} connectNulls={false} isAnimationActive={false} />}
        </LineChart>
      </ResponsiveContainer>
      {hasVolume && <p className="comparison-note">Timing is approximate. USB and Wi-Fi can have different delays.</p>}
    </div>
  );
}
