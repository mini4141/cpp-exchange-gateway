#!/usr/bin/env bash
# Idempotent: removes what would block terraform destroy, then destroys. Safe to re-run.
set -uo pipefail
cd "$(dirname "$0")/.."
source scripts/lib-aws.sh
export TF_VAR_allowed_cidr=127.0.0.1/32
bash scripts/make-certs.sh
$TF init -input=false >/dev/null
if $TF state list 2>/dev/null | grep -q .; then
  for service in console gateway simulator observability; do
    aws ecs update-service --cluster ceg --service "$service" --desired-count 0 >/dev/null 2>&1 || true
  done
  for image in $IMAGES; do
    IDS="$(aws ecr list-images --repository-name "ceg/$image" --query 'imageIds[*]' --output json 2>/dev/null || echo '[]')"
    [ "$IDS" = "[]" ] || aws ecr batch-delete-image --repository-name "ceg/$image" --image-ids "$IDS" >/dev/null || true
  done
  $TF destroy -auto-approve -input=false || $TF destroy -auto-approve -input=false || exit 1
else
  echo "terraform state is empty: nothing to destroy"
fi
echo "end $(date -u +%FT%TZ)" >> .local/cloud-window.txt
cat .local/cloud-window.txt
