#pragma once
namespace tb::hawk_detail {
enum StageResult {success,local_directory_failed,local_file_exists,integrity_or_provisioning_failure,permission_denied,incomplete_cleanup};
}
