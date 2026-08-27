import { useSimulation } from './lib/useSimulation.js';
import TopNav from './components/TopNav.jsx';
import GraphCanvas from './components/GraphCanvas.jsx';
import ControlPanel from './components/ControlPanel.jsx';
import ChaosConsole from './components/ChaosConsole.jsx';
import TelemetryChart from './components/TelemetryChart.jsx';
import WorkerTable from './components/WorkerTable.jsx';
import DecisionStream from './components/DecisionStream.jsx';

export default function App() {
  const sim = useSimulation();

  return (
    <div className="flex h-screen flex-col bg-canvas text-text-primary">
      <TopNav
        superstep={sim.superstep}
        levelsCount={sim.levels.length}
        activeCount={sim.activeIds.size}
        engineState={sim.engineState}
      />

      <main className="grid min-h-0 flex-1 grid-cols-2">
        {/* Left pane: graph canvas + execution/chaos controls */}
        <section className="flex min-h-0 flex-col border-r border-border">
          <div className="min-h-0 flex-[2] border-b border-border bg-canvas p-2">
            <GraphCanvas
              graph={sim.graph}
              nodeLabel={sim.nodeLabel}
              baseline={sim.baseline}
              settledIds={sim.settledIds}
              activeIds={sim.activeIds}
              nodeOwner={sim.nodeOwner}
              migration={sim.migration}
            />
          </div>
          <div className="flex min-h-0 flex-1 flex-col bg-surface">
            <ControlPanel engineState={sim.engineState} onRun={sim.run} onPause={sim.pause} onReset={sim.reset} />
            <ChaosConsole chaos={sim.chaos} setChaos={sim.setChaos} onKillWorker={sim.killWorker} workerStats={sim.workerStats} />
          </div>
        </section>

        {/* Right pane: EWMA telemetry + AI decision audit stream */}
        <section className="flex min-h-0 flex-col">
          <div className="flex min-h-0 flex-[3] flex-col border-b border-border bg-surface">
            <div className="min-h-0 flex-1 p-2">
              <TelemetryChart data={sim.telemetryHistory} />
            </div>
            <div className="border-t border-border">
              <WorkerTable workerStats={sim.workerStats} nodeOwner={sim.nodeOwner} />
            </div>
          </div>
          <div className="min-h-0 flex-[2] bg-canvas">
            <DecisionStream decisions={sim.decisionLog} />
          </div>
        </section>
      </main>
    </div>
  );
}
