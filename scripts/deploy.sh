#!/usr/bin/env bash
# Local images -> ECR, RDS and Fargate through Terraform, migrations as a one-off task, then start.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/lib-aws.sh
aws sts get-caller-identity --query Arn --output text | redact
bash scripts/make-certs.sh
for image in $IMAGES; do docker image inspect "ceg-$image:dev" >/dev/null; done

TF_VAR_allowed_cidr="$(curl -fsS https://checkip.amazonaws.com | tr -d '\r\n')/32"
export TF_VAR_allowed_cidr
grep -q "start" .local/cloud-window.txt 2>/dev/null || echo "start $(date -u +%FT%TZ)" > .local/cloud-window.txt
$TF init -input=false >/dev/null
$TF apply -auto-approve -input=false

REGISTRY="$($TF output -raw registry)"
aws ecr get-login-password | docker login --username AWS --password-stdin "$REGISTRY" 2>/dev/null
for image in $IMAGES; do
  docker tag "ceg-$image:dev" "$REGISTRY/ceg/$image:latest"
  docker push -q "$REGISTRY/ceg/$image:latest" | redact &
done
wait
docker logout "$REGISTRY" >/dev/null

echo "== migrations"
TASK="$(aws ecs run-task --cluster ceg --task-definition ceg-migrate --launch-type FARGATE \
  --network-configuration "$($TF output -raw task_network)" --query 'tasks[0].taskArn' --output text)"
aws ecs wait tasks-stopped --cluster ceg --tasks "$TASK"
aws logs tail /ecs/ceg/migrate --format short | cat
CODE="$(aws ecs describe-tasks --cluster ceg --tasks "$TASK" --query 'tasks[0].containers[0].exitCode' --output text)"
[ "$CODE" = 0 ] || { echo "migration task ended with $CODE" >&2; exit 1; }

echo "== services"
TF_VAR_desired_count=1 $TF apply -auto-approve -input=false >/dev/null
CONSOLE_URL="$($TF output -raw console_url)"
trading() { curl -fsS "$CONSOLE_URL/api/events" | grep -q fix_active; }
wait_for 300 "the FIX session on AWS" trading
echo "console  $CONSOLE_URL"
echo "grafana  $($TF output -raw grafana_url)"
