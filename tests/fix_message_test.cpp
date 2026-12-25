#include "gateway/fix/message.hpp"

#include <gtest/gtest.h>

#include <string>

namespace ceg::fix {

TEST(FixMessage, EncodesAnOrderThatDecodesToTheSameValues) {
  Encoder encoder('D', "CEG", "SIMEX", 42, 1'766'620'800'123);
  encoder.field(tag::ClOrdID, "ab12cd-42").field(tag::Symbol, "ALFA").price(tag::Price, 1'012'500);
  const std::string wire(encoder.finish());

  const auto frame = next_frame(wire);
  ASSERT_EQ(frame.status, FrameStatus::Complete);
  ASSERT_EQ(frame.size, wire.size());
  const Message message(wire);
  EXPECT_EQ(message.type(), 'D');
  EXPECT_EQ(message.seq(), 42U);
  EXPECT_EQ(message.get(tag::ClOrdID), "ab12cd-42");
  EXPECT_EQ(message.get(tag::SendingTime), "20251225-00:00:00.123");
  EXPECT_EQ(message.get(tag::Price), "101.2500");
  EXPECT_EQ(parse_price(message.get(tag::Price)), 1'012'500);
}

TEST(FixMessage, WaitsForTheRestOfAPartialFrame) {
  Encoder encoder('0', "CEG", "SIMEX", 1, 0);
  const std::string wire(encoder.finish());
  for (std::size_t size = 0; size < wire.size(); ++size) {
    EXPECT_EQ(next_frame(std::string_view(wire).substr(0, size)).status, FrameStatus::Incomplete);
  }
}

TEST(FixMessage, RejectsAChangedByte) {
  Encoder encoder('0', "CEG", "SIMEX", 1, 0);
  std::string wire(encoder.finish());
  wire[wire.find("CEG")] = 'X';
  EXPECT_EQ(next_frame(wire).status, FrameStatus::Corrupt);
}

}  // namespace ceg::fix
