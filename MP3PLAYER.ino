// ===== 필요한 라이브러리 포함 =====
#include <SD.h>      // SD 카드 파일 시스템 라이브러리 - 파일 읽기/쓰기 기능 제공
#include <SPI.h>     // SPI 통신 라이브러리 - SD 카드와 시리얼 통신을 위한 프로토콜
#include <I2S.h>     // I2S 오디오 통신 라이브러리 - 고품질 디지털 오디오 전송용

// ===== SD 카드 SPI 통신 핀 정의 (Pico W 기본 SPI 핀 사용) =====
#define SD_CS     17   // SD 카드 칩 셀렉트(CS) 핀 - SD 카드 선택 신호
#define SPI_MOSI  19   // Master Out Slave In - 마이크로컨트롤러에서 SD 카드로 데이터 전송
#define SPI_MISO  16   // Master In Slave Out - SD 카드에서 마이크로컨트롤러로 데이터 수신
#define SPI_SCK   18   // Serial Clock - SPI 통신 동기화를 위한 클럭 신호

// ===== I2S 디지털 오디오 출력 핀 정의 (Pico W에서 사용 가능한 핀) =====
#define I2S_BCLK  10   // Bit Clock - 오디오 비트 전송 타이밍 클럭
#define I2S_LRC   11   // Left/Right Channel Clock - 좌/우 채널 구분 신호 (사용되지 않음)
#define I2S_DIN   13   // Data Input - 실제 오디오 PCM 데이터 전송 핀

// ===== 전역 객체 및 변수 선언 =====
I2S i2s(OUTPUT);       // I2S 객체를 출력 모드로 생성 - 오디오 출력 담당
bool isPlaying = false; // 현재 오디오 재생 중인지 상태를 추적하는 플래그

void setup() {
  // ===== SPI 통신 초기화 (SD 카드와의 통신을 위해) =====
  SPI.setRX(SPI_MISO);   // SPI 수신 핀을 MISO로 설정
  SPI.setTX(SPI_MOSI);   // SPI 송신 핀을 MOSI로 설정  
  SPI.setSCK(SPI_SCK);   // SPI 클럭 핀을 SCK로 설정
  
  // SD 카드 초기화 시도 - 실패시 무한루프로 프로그램 중단
  if (!SD.begin(SD_CS, SPI)) {
    while (1);  // 초기화 실패시 여기서 멈춤 (에러 처리)
  }

  // ===== I2S 오디오 출력 초기화 =====
  i2s.setBCLK(I2S_BCLK);  // I2S 비트 클럭 핀 설정
  i2s.setDATA(I2S_DIN);   // I2S 데이터 출력 핀 설정
  
  // I2S를 44.1kHz 샘플레이트로 초기화 - 실패시 무한루프
  if (!i2s.begin(44100)) {
    while (1);  // 초기화 실패시 여기서 멈춤 (에러 처리)
  }

  // ===== WAV 파일 재생 시작 =====
  playWAV("1.WAV");  // SD 카드의 "1.WAV" 파일을 재생
}

void loop() {
  // ===== 메인 루프 - 재생 중일 때만 동작 =====
  if (isPlaying) {    // 오디오가 재생 중인 경우에만
    delay(10);        // 10ms 대기 - CPU 사용률을 줄이고 다른 작업 여유 제공
  }
  // isPlaying이 false면 아무것도 하지 않고 계속 루프
}

void playWAV(const char* filename) {
  // ===== WAV 파일 재생 함수 시작 =====
  isPlaying = true;  // 재생 상태를 true로 설정
  
  // SD 카드에서 지정된 파일명의 WAV 파일 열기
  File wavFile = SD.open(filename);
  if (!wavFile) {           // 파일 열기 실패시
    isPlaying = false;      // 재생 상태를 false로 변경
    return;                 // 함수 종료
  }

  // ===== WAV 파일 RIFF 헤더 읽기 및 검증 =====
  char riffHeader[12];                    // RIFF 헤더 저장용 배열 (12바이트)
  wavFile.readBytes(riffHeader, 12);      // 파일에서 첫 12바이트 읽기
  
  // RIFF 시그니처와 WAVE 포맷 확인
  // riffHeader[0-3]: "RIFF", riffHeader[4-7]: 파일크기, riffHeader[8-11]: "WAVE"
  if (strncmp(riffHeader, "RIFF", 4) != 0 || strncmp(riffHeader + 8, "WAVE", 4) != 0) {
    wavFile.close();        // 유효하지 않은 WAV 파일이면 파일 닫기
    isPlaying = false;      // 재생 상태 해제
    return;                 // 함수 종료
  }
  
  // ===== WAV 파일 청크 분석을 위한 변수 초기화 =====
  uint32_t dataStart = 0;         // 오디오 데이터 시작 위치 (바이트 오프셋)
  uint32_t dataSize = 0;          // 오디오 데이터 총 크기 (바이트)
  uint32_t sampleRate = 44100;    // 샘플링 레이트 (기본값: 44.1kHz)
  uint16_t numChannels = 2;       // 채널 수 (기본값: 스테레오)
  uint16_t bitsPerSample = 16;    // 샘플당 비트 수 (기본값: 16비트)
  bool foundFmt = false;          // fmt 청크 발견 여부 플래그
  bool foundData = false;         // data 청크 발견 여부 플래그
  
  // ===== WAV 파일의 모든 청크를 순회하며 필요한 정보 추출 =====
  while (wavFile.available() && !(foundFmt && foundData)) {
    char chunkId[4];        // 청크 식별자 (4바이트)
    uint32_t chunkSize;     // 청크 데이터 크기
    
    wavFile.readBytes(chunkId, 4);              // 청크 ID 읽기 (예: "fmt ", "data")
    wavFile.read((uint8_t*)&chunkSize, 4);      // 청크 크기 읽기 (4바이트 정수)
    
    // ===== fmt 청크 처리 (오디오 포맷 정보) =====
    if (strncmp(chunkId, "fmt ", 4) == 0) {
      // fmt 청크에서 오디오 포맷 정보 추출
      uint16_t audioFormat;                           // 오디오 포맷 (1=PCM)
      wavFile.read((uint8_t*)&audioFormat, 2);        // 오디오 포맷 읽기
      wavFile.read((uint8_t*)&numChannels, 2);        // 채널 수 읽기 (1=모노, 2=스테레오)
      wavFile.read((uint8_t*)&sampleRate, 4);         // 샘플링 레이트 읽기 (Hz)
      wavFile.seek(wavFile.position() + 6);           // byteRate(4) + blockAlign(2) 건너뛰기
      wavFile.read((uint8_t*)&bitsPerSample, 2);      // 샘플당 비트 수 읽기
      
      // 지원하지 않는 포맷 확인 (PCM 16비트만 지원)
      if (audioFormat != 1 || bitsPerSample != 16) {
        wavFile.close();        // 지원하지 않는 포맷이면 파일 닫기
        isPlaying = false;      // 재생 상태 해제
        return;                 // 함수 종료
      }
      
      // fmt 청크에 추가 데이터가 있으면 건너뛰기 (확장 포맷 정보)
      if (chunkSize > 16) {
        wavFile.seek(wavFile.position() + chunkSize - 16);
      }
      
      foundFmt = true;  // fmt 청크 처리 완료 플래그 설정
      
    // ===== data 청크 처리 (실제 오디오 PCM 데이터) =====
    } else if (strncmp(chunkId, "data", 4) == 0) {
      dataStart = wavFile.position();   // 현재 파일 위치를 데이터 시작점으로 저장
      dataSize = chunkSize;             // 오디오 데이터의 총 크기 저장
      foundData = true;                 // data 청크 발견 플래그 설정
      break;                            // data 청크를 찾았으므로 루프 종료
    } else {
      // ===== 기타 청크들 건너뛰기 (JUNK, LIST, INFO 등) =====
      wavFile.seek(wavFile.position() + chunkSize);  // 해당 청크 크기만큼 파일 포인터 이동
    }
  }
  
  // ===== 필수 청크 확인 =====
  if (!foundFmt || !foundData) {    // fmt 또는 data 청크가 없으면
    wavFile.close();                // 파일 닫기
    isPlaying = false;              // 재생 상태 해제
    return;                         // 함수 종료
  }
  
  // ===== I2S를 WAV 파일의 샘플레이트에 맞게 재설정 =====
  i2s.end();                        // 기존 I2S 연결 종료
  if (!i2s.begin(sampleRate)) {     // 새로운 샘플레이트로 I2S 재시작
    wavFile.close();                // 실패시 파일 닫기
    isPlaying = false;              // 재생 상태 해제
    return;                         // 함수 종료
  }
  
  // ===== 오디오 데이터 재생을 위한 버퍼 설정 =====
  const int bufferSize = 1024;      // 한 번에 처리할 데이터 크기 (1KB)
  uint8_t buffer[bufferSize];       // 오디오 데이터 임시 저장용 버퍼
  
  // ===== 파일 포인터를 오디오 데이터 시작점으로 이동 =====
  wavFile.seek(dataStart);          // data 청크의 실제 데이터 시작 위치로 이동
  
  // ===== 오디오 데이터 읽기 및 I2S로 실시간 재생 =====
  uint32_t bytesRead = 0;           // 지금까지 읽은 총 바이트 수
  while (bytesRead < dataSize && isPlaying) {  // 모든 데이터를 읽을 때까지 또는 재생 중단까지
    // 이번에 읽을 데이터 크기 계산 (남은 데이터와 버퍼 크기 중 작은 값)
    size_t toRead = min(bufferSize, dataSize - bytesRead);
    
    // SD 카드에서 오디오 데이터를 버퍼로 읽기
    size_t read = wavFile.read(buffer, toRead);
    
    if (read == 0) break;           // 더 이상 읽을 데이터가 없으면 종료
    
    // ===== I2S로 오디오 데이터 전송 (버퍼링 처리) =====
    size_t totalWritten = 0;        // 실제로 I2S에 전송된 바이트 수
    while (totalWritten < read) {   // 읽은 모든 데이터를 전송할 때까지 반복
      // I2S 버퍼에 데이터 쓰기 시도
      size_t written = i2s.write(buffer + totalWritten, read - totalWritten);
      if (written == 0) {           // I2S 버퍼가 가득 찬 경우
        delay(1);                   // 1ms 대기 후 재시도 (버퍼 비워질 때까지)
        continue;                   // 다시 쓰기 시도
      }
      totalWritten += written;      // 전송된 바이트 수 누적
    }
    
    bytesRead += read;              // 총 처리된 바이트 수 업데이트
  }
  
  // ===== WAV 파일 재생 완료 후 정리 =====
  wavFile.close();                  // 파일 닫기로 리소스 해제
  isPlaying = false;                // 재생 상태를 false로 변경하여 재생 완료 표시
}