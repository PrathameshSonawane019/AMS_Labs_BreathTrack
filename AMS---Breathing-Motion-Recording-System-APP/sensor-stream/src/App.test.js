import { render, screen } from '@testing-library/react';
import { MemoryRouter } from 'react-router-dom';
import App from './App';

test('opens the combined IMU breathing graph on the recording dashboard', () => {
  const socket = jest.spyOn(window, 'WebSocket').mockImplementation(() => ({ close() {} }));
  try {
    render(<MemoryRouter initialEntries={['/main']}><App /></MemoryRouter>);
    expect(screen.getByRole('heading', { name: 'Combined IMU breathing pattern' })).toBeVisible();
    expect(screen.getByRole('button', { name: /Start sensor stream/ })).toBeVisible();
  } finally {
    socket.mockRestore();
  }
});
