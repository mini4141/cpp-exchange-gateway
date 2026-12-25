#!/usr/bin/env bash
# Captures the proof of a phase: capture-proof.sh phase1-local | phase2-cloud
# phase1-local expects the running stack; run scripts/test-all.sh first for the test reports.
set -euo pipefail
cd "$(dirname "$0")/.."
PHASE="${1:?phase1-local or phase2-cloud}"
OUT="proof/$PHASE"
mkdir -p "$OUT/logs" "$OUT/screenshots" "$OUT/tests"
export SHOTS_DIR="/repo/$OUT/screenshots"

faults() {  # lose market data, cut its connection and lose three execution reports
  local kind
  for kind in md-skip md-disconnect fix-drop; do
    docker compose exec -T simulator python -c "import ssl,urllib.request as u; print(u.urlopen(u.Request('https://localhost:8443/admin/faults/$kind', method='POST'), context=ssl._create_unverified_context()).read().decode())"
    sleep 4
  done
}

if [ "$PHASE" = phase1-local ]; then
  source scripts/lib.sh
  echo "== FIX session with injected faults"
  SINCE="$(date -u +%FT%TZ)"
  { echo "# faults injected at the simulator"; faults; echo; echo "# gateway";
    docker compose logs --no-log-prefix --since "$SINCE" gateway | grep -vE 'fill_booked'; echo; echo "# simulator";
    docker compose logs --no-log-prefix --since "$SINCE" simulator; } > "$OUT/logs/session.txt"
  docker compose logs --no-log-prefix gateway | grep fill_booked | tail -20 > "$OUT/logs/gateway-fills.txt" || true

  echo "== isolation and query plans"
  bash scripts/isolation-demo.sh > "$OUT/logs/isolation.txt"
  sql < db/explain.sql > "$OUT/logs/explain.txt"

  echo "== perf"
  # perf shares the gateway's PID namespace. WSL2 offers no hardware counters, hence cpu-clock.
  docker run --rm --privileged --pid container:ceg-gateway-1 --label project=cpp-exchange-gateway ceg-deps:dev bash -c '
    PERF=$(ls /usr/lib/linux-tools-*/perf /usr/lib/linux-tools/*/perf 2>/dev/null | head -1)
    PID=$(pgrep -x ceg-gateway | head -1)
    $PERF record -e cpu-clock -F 999 -g -p "$PID" -o /tmp/perf.data -- sleep 10 2>&1 | tail -2
    echo; $PERF report -i /tmp/perf.data --symfs "/proc/$PID/root" --stdio --no-children -g none --percent-limit 0.3 2>/dev/null | grep -v "^$" | head -45' \
    > "$OUT/logs/perf.txt" || echo "perf failed, see perf.txt"

  echo "== live latency"
  quantile() { docker compose exec -T prometheus wget -qO- "http://localhost:9090/api/v1/query?query=histogram_quantile($1,sum%20by%20(le)%20(increase(gateway_tick_to_order_seconds_bucket%5B2m%5D)))" | json '(Number(j.data.result[0].value[1])*1e6).toFixed(1)'; }
  sleep 60  # the profile above slows the threads down; measure without it
  sed -i '/^== live run/,$d' "$OUT/logs/benchmark.txt"
  {
    echo "== live run: tick receipt to order written, last 2 minutes, from the Prometheus histogram"
    echo "p50 $(quantile 0.5) us"
    echo "p99 $(quantile 0.99) us"
    echo "Docker Desktop on the laptop named above, IDLE_STRATEGY=spin, same build flags. Container numbers, not exchange-grade latency."
  } >> "$OUT/logs/benchmark.txt"

  echo "== screenshots"
  scripts/playwright.sh proof.capture.ts --grep "console|grafana"
  scripts/drill.sh | tee "$OUT/logs/drill.txt"
  CHART_SECONDS=1 REPORT=ignore scripts/playwright.sh proof.capture.ts --grep drill
else
  source scripts/lib-aws.sh
  BASE_URL="$($TF output -raw console_url)"
  GRAFANA_URL="$($TF output -raw grafana_url)"
  export BASE_URL GRAFANA_URL NETWORK=bridge
  {
    echo "# Deployed $(date -u +%FT%TZ), region $AWS_REGION"
    $TF state list
    echo; echo "# ECS services"
    aws ecs describe-services --cluster ceg --services gateway simulator console observability \
      --query 'services[].{name:serviceName,status:status,running:runningCount,desired:desiredCount,launch:launchType}' --output table
    echo "# RDS"
    aws rds describe-db-instances --db-instance-identifier ceg \
      --query 'DBInstances[].{id:DBInstanceIdentifier,class:DBInstanceClass,engine:EngineVersion,status:DBInstanceStatus,public:PubliclyAccessible,encrypted:StorageEncrypted,multiAZ:MultiAZ}' --output table
    echo "# Load balancer targets"
    for tg in $(aws elbv2 describe-target-groups --query "TargetGroups[?starts_with(TargetGroupName,'ceg-')].TargetGroupArn" --output text | tr -d '\r'); do
      aws elbv2 describe-target-health --target-group-arn "$tg" --query 'TargetHealthDescriptions[].{port:Target.Port,health:TargetHealth.State}' --output table
    done
    echo "# ECR images"
    for image in $IMAGES; do
      aws ecr describe-images --repository-name "ceg/$image" --query 'imageDetails[].{repo:repositoryName,tag:imageTags[0],bytes:imageSizeInBytes}' --output text
    done
  } | redact > "$OUT/resources.txt"
  OUT_DIR="/repo/$OUT/tests" scripts/playwright.sh console.spec.ts
  scripts/cloud-drill.sh | tee "$OUT/logs/cloud-drill.txt"
  CONSOLE_NAME=cloud-console GRAFANA_NAME=cloud-grafana CHART_SECONDS=60 REPORT=ignore \
    scripts/playwright.sh proof.capture.ts --grep "console|grafana"
  for service in gateway simulator console; do
    aws logs tail "/ecs/ceg/$service" --since 30m --format short | grep -v fill_booked | tail -60 | redact > "$OUT/logs/cloudwatch-$service.txt"
  done
fi
rm -f "$OUT/tests/ignore.xml"
echo "proof written to $OUT"
